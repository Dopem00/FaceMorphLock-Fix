// FaceMorphLock Fix - Copyright (C) 2026 Dopem - https://github.com/Dopem00/FaceMorphLock-Fix
// SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE and NOTICE; credit "FaceMorphLock Fix by Dopem" must be kept)
#include "PCH.h"
#include "LogFile.h"
#include "Notice.h"
#include "Pattern.h"
#include "Targets.h"

// Face Morph Lock Fix.
//
// Skyrim's function that applies one face morph to a head shape (Address Library ID 26917 on AE) locks the shape's
// dynamic vertex data with BSDynamicTriShape::LockDynamicData (ID 70950). It then checks
//     shape vertex count (BSTriShape +0x15A) < morph vertex count (morph +0x30)
// and, when the .tri morph has more vertices than the head mesh, jumps straight to its epilogue (+0x4A5) without
// calling UnlockDynamicData (ID 70952). Every such morph leaks one count of the shape's spin lock. The first other job
// thread that morphs the same face spins on that lock forever, the JobListManager never finishes its lists and the
// main thread waits for it in ID 35409: the game freezes for good.
//
// The fix repoints that one early-exit jump to a small cave that unlocks the shape first and then jumps to the same
// epilogue. The morph is still skipped, exactly as before; only the lock is released. Every byte the patch relies on
// is checked first; on any mismatch nothing is written.
//
// SE 1.5.97 and VR 1.4.15 (not tested in game yet): the same function is SE ID 26342, lock 69566, unlock 69568. Sources:
// meh321's SE->AE address match (se-ae-attempted-match.csv in alandtse/skyrim_vr_address_library) maps SE 0x1403D6410
// (ID 26342) onto AE 1.6.318 0x1403EE300 (ID 26917) and the two lock functions onto 70950 / 70952; the function is
// 0x4D0 bytes long on all three runtimes. The VR Address Library (addrlib.csv in the same repo) maps those SE IDs to VR.
// The pattern is the AE one at the same offsets; on VR the BSTriShape runtime data sits 0x40 further (CommonLibVR
// BSTriShape.h: 0x158 / 0x198), so the vertex count read is [rdi+0x19A]. On a mismatch the whole function is written
// to the log so a player can send it to us.
//
// 1.1.1: a player's dump of SE 1.5.97 shows the same function as AE 1.7.104 at the same offsets (lock +0x57, unlock
// +0x472, epilogue +0x4A5), except the check: `cmp ecx,ebx / setae cl / test cl,cl / jz epilogue` (jz at +0x85) where
// AE has `cmp ecx,ebx / jb epilogue` (+0x80). The jz is taken when the shape has fewer vertices than the morph and
// skips the unlock the same way. SE repoints that jz to the same cave. VR tries both shapes (its code is not seen yet).
//
// 1.1.1, VR: 1.1.0 failed to load on VR 1.4.15 ("Failed to find the id within the address library; 26342"): SE ID 26342
// is in the VR Address Library's match list (addrlib.csv) but not in the database it ships (database.csv). VR now uses
// the three functions' fixed offsets (Targets.h), and on SE / AE every ID is looked up in the loaded table first: a
// missing ID or address library file is one "not applied" line, never a load error.
//
// 1.2.0: the cave also tells Notice.cpp which NPC and head part the fix stepped in for (log + on-screen notice). The
// jump site, the byte check and the unlock are the same as in 1.1.1.

namespace
{
	using fml::Target;
	using fml::kFunctionSize;

	// times the leak path was taken (and unlocked) since the game started; written by the cave with lock inc
	std::atomic<std::uint64_t> g_unlocks{ 0 };
	std::uint64_t              g_lastLogged{ 0 };
	bool                       g_applied{ false };

	void SetupLog()
	{
		const auto path = SKSE::log::log_directory();
		if (!path) {
			return;
		}
		auto sink = std::make_shared<spdlog::sinks::ostream_sink_mt>(fml::OpenLog(*path / "FaceMorphLockFix.log"));
		auto log = std::make_shared<spdlog::logger>("FaceMorphLockFix", std::move(sink));
		log->set_level(spdlog::level::info);
		log->flush_on(spdlog::level::info);
		spdlog::set_default_logger(std::move(log));
		spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] %v");
	}

	struct UnlockCave : Xbyak::CodeGenerator
	{
		UnlockCave(std::uintptr_t a_counter, std::uintptr_t a_unlock, std::uintptr_t a_record, std::uintptr_t a_epilogue)
		{
			// The volatile registers are free here: the epilogue restores only callee-saved registers and returns nothing.
			// rsp is 16-byte aligned at this point of 26917 (7 pushes + sub rsp,0x60), so the calls keep the ABI.
			// The same holds at SE's jz: same frame, rdi still the shape, the flags and cl are not read after it.
			mov(rax, a_counter);
			lock();
			inc(qword[rax]);
			mov(rcx, rdi);
			mov(rax, a_unlock);
			call(rax);
			// 1.2.0: notice::Record(shape, morph vertex count); rdi and ebx are callee-saved, so the unlock kept them
			mov(rcx, rdi);
			mov(edx, ebx);
			mov(rax, a_record);
			call(rax);
			mov(rax, a_epilogue);
			jmp(rax);
		}
	};

	// "ID 26917" for an Address Library ID, "offset 0x3E5D80" for a fixed offset (VR)
	std::string Where(const Target& a_target, std::uint64_t a_value)
	{
		return a_target.byOffset ? std::format("offset 0x{:X}", a_value) : std::format("ID {}", a_value);
	}

	// the function's code as hex, 32 bytes a line, so a player on an untested runtime can send it to us
	void LogCode(const Target& a_target, std::uintptr_t a_func, std::uintptr_t a_lockFn, std::uintptr_t a_unlockFn)
	{
		const auto base = REL::Module::get().base();
		logger::warn("code dump for the author: {} {} {} at +0x{:X}, lock {} at +0x{:X}, unlock {} at +0x{:X}, {} bytes:",
			a_target.runtime, REL::Module::get().version().string("."sv), Where(a_target, a_target.applyFaceMorph), a_func - base,
			Where(a_target, a_target.lockDynamicData), a_lockFn - base, Where(a_target, a_target.unlockDynamicData), a_unlockFn - base,
			kFunctionSize);
		const auto code = reinterpret_cast<const std::uint8_t*>(a_func);
		for (std::size_t line = 0; line < kFunctionSize; line += 32) {
			std::string hex;
			for (std::size_t i = line; i < line + 32 && i < kFunctionSize; ++i) {
				hex += std::format("{:02X} ", code[i]);
			}
			hex.pop_back();
			logger::warn("  +{:03X}: {}", line, hex);
		}
		logger::warn("code dump end");
	}

	struct Addresses
	{
		std::array<std::uintptr_t, 3> fix;     // face morph, lock, unlock
		std::array<std::uintptr_t, 3> notice;  // 0 for one not found: that part of the notice is off
	};

	// the three functions' addresses (and the notice's, 1.2.0), or nothing (with one log line) when the fix's cannot be
	// found; never ends the game
	std::optional<Addresses> Resolve(const Target& a_target)
	{
		const auto                         base = REL::Module::get().base();
		const std::array<std::uint64_t, 6> wanted{ a_target.applyFaceMorph, a_target.lockDynamicData, a_target.unlockDynamicData,
			a_target.notice[0], a_target.notice[1], a_target.notice[2] };
		if (a_target.byOffset) {
			return Addresses{ { base + wanted[0], base + wanted[1], base + wanted[2] }, { base + wanted[3], base + wanted[4], base + wanted[5] } };
		}

		// CommonLib ends the game when the address library file is missing; here that is one log line
		const auto ver = REL::Module::get().version();
		const auto file = REL::Module::IsAE() ? std::format("Data/SKSE/Plugins/versionlib-{}.bin", ver.string()) :
		                                        std::format("Data/SKSE/Plugins/version-{}.bin", ver.string());
		std::error_code ec;
		if (!std::filesystem::exists(file, ec)) {
			logger::warn("not applied: the Address Library file {} was not found (install Address Library for SKSE Plugins), nothing patched", file);
			return std::nullopt;
		}

		// every (ID, offset) pair of the loaded address library; reading it never fails on a missing ID, REL::ID would
		const REL::Offset2ID table;
		const auto           found = fml::FindIDs(table, wanted);
		for (std::size_t i = 0; i < 3; ++i) {
			if (found[i] == 0) {
				logger::warn("not applied: Address Library ID {} is not in this game's address library, nothing patched", wanted[i]);
				return std::nullopt;
			}
		}
		Addresses addresses{ { base + found[0], base + found[1], base + found[2] }, {} };
		for (std::size_t i = 3; i < wanted.size(); ++i) {
			if (found[i] == 0) {
				logger::info("notice: Address Library ID {} is not in this game's address library; the log has less detail", wanted[i]);
			} else {
				addresses.notice[i - 3] = base + found[i];
			}
		}
		return addresses;
	}

	void Install()
	{
		const auto ver = REL::Module::get().version();
		logger::info("Skyrim {}", ver.string("."sv));

		const Target& target = REL::Module::IsVR() ? fml::kVR : REL::Module::IsAE() ? fml::kAE : fml::kSE;
		if (!target.untested.empty()) {
			logger::info("{}", target.untested);
		}
		if (REL::Module::IsVR() && ver != REL::Version(fml::kVRVersion)) {
			logger::warn("not applied: the VR offsets are for Skyrim VR 1.4.15.0 only, nothing patched");
			return;
		}

		const auto addresses = Resolve(target);
		if (!addresses) {
			return;
		}
		const auto [func, lockFn, unlockFn] = addresses->fix;
		const auto epilogue = func + fml::kEpilogue;
		const auto bytes = reinterpret_cast<const std::uint8_t*>(func);

		const auto [form, match] = fml::MatchAny(bytes, func, lockFn, unlockFn, target.vertexCountOffset, target.forms);
		const auto jb = func + form->jcc;

		if (match.foreign) {
			logger::warn("not applied: the early exit in {} already jumps out of the function (0x{:X}); another plugin has patched this spot",
				Where(target, target.applyFaceMorph), match.jccTarget);
			return;
		}

		if (!match.ok()) {
			logger::warn("not applied (bytes differ): {} at 0x{:X} is not the expected code (lock {}, check {}, unlock {}, epilogue {}), nothing patched",
				Where(target, target.applyFaceMorph), func, match.lockOk, match.checkOk, match.unlockOk, match.epilogueOk);
			LogCode(target, func, lockFn, unlockFn);
			return;
		}

		fml::notice::Init(target.vertexCountOffset, addresses->notice);
		UnlockCave code(reinterpret_cast<std::uintptr_t>(&g_unlocks), unlockFn, reinterpret_cast<std::uintptr_t>(&fml::notice::Record), epilogue);
		code.ready();
		// the SKSE trampoline is executable memory within rel32 reach of the game
		auto&      trampoline = SKSE::GetTrampoline();
		const auto cave = reinterpret_cast<std::uintptr_t>(trampoline.allocate(code.getSize()));
		std::memcpy(reinterpret_cast<void*>(cave), code.getCode(), code.getSize());
		FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(cave), code.getSize());
		const auto rel = static_cast<std::int64_t>(cave) - static_cast<std::int64_t>(jb + 6);
		if (rel < INT32_MIN || rel > INT32_MAX) {
			logger::warn("not applied: no code memory within jump reach of the game (cave at 0x{:X}), nothing patched", cave);
			return;
		}

		std::array<std::uint8_t, 6> expected{};
		std::memcpy(expected.data(), reinterpret_cast<const void*>(jb), expected.size());
		const auto patch = fml::JccTo(bytes, form->jcc, static_cast<std::int32_t>(rel));
		if (!REL::safe_write(jb, patch.data(), patch.size(), expected)) {
			logger::warn("not applied: the write check at 0x{:X} failed, nothing patched", jb);
			return;
		}

		g_applied = true;
		logger::info("applied: {} +0x{:X} (early exit when the face morph has more vertices than the head mesh) now unlocks the shape first; cave at 0x{:X}",
			Where(target, target.applyFaceMorph), form->jcc, cave);
		if (!target.untested.empty()) {
			logger::info("{} {}: the code matched the expected pattern byte for byte ({} at +0x{:X}); please tell the author (GitHub or Nexus) that it applied on your runtime",
				target.runtime, ver.string("."sv), form->name, form->jcc);
		}
	}

	void ReportCount()
	{
		const auto count = g_unlocks.load(std::memory_order_relaxed);
		if (g_applied && count != g_lastLogged) {
			logger::info("leak path taken {} time(s) since the game started; each would have left a face locked", count);
			g_lastLogged = count;
			fml::notice::LogCounts();
		}
	}

	void OnMessage(SKSE::MessagingInterface::Message* a_msg)
	{
		switch (a_msg->type) {
		case SKSE::MessagingInterface::kPostLoadGame:
		case SKSE::MessagingInterface::kSaveGame:
		case SKSE::MessagingInterface::kNewGame:
			ReportCount();
			break;
		default:
			break;
		}
	}
}

SKSE_PLUGIN_LOAD(const SKSE::LoadInterface* a_skse)
{
	SKSE::Init(a_skse, { .log = false, .trampoline = true, .trampolineSize = 128 });
	SetupLog();
	logger::info("FaceMorphLockFix {} loading", SKSE::GetPluginVersion().string("."sv));
	Install();
	if (const auto messaging = SKSE::GetMessagingInterface()) {
		messaging->RegisterListener(OnMessage);
	}
	return true;
}
