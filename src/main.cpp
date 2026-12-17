// FaceMorphLock Fix - Copyright (C) 2026 Dopem - https://github.com/Dopem00/FaceMorphLock-Fix
// SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE and NOTICE; credit "FaceMorphLock Fix by Dopem" must be kept)
#include "PCH.h"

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

namespace
{
	struct Target
	{
		std::string_view runtime;
		std::uint64_t    applyFaceMorphID;
		std::uint64_t    lockDynamicDataID;
		std::uint64_t    unlockDynamicDataID;
		std::uint32_t    vertexCountOffset;  // BSTriShape vertex count, read by movzx ecx,word [rdi+disp32]
		bool             tested;
	};

	// AE (1.6.x / 1.7.x) Address Library IDs
	constexpr Target kAE{ "AE"sv, 26917, 70950, 70952, 0x15A, true };
	// SE 1.5.97 IDs; the VR Address Library maps the same IDs on VR 1.4.15
	constexpr Target kSE{ "SE"sv, 26342, 69566, 69568, 0x15A, false };
	constexpr Target kVR{ "VR"sv, 26342, 69566, 69568, 0x19A, false };

	constexpr std::size_t kFunctionSize = 0x4D0;  // AE 1.6.318, SE 1.5.97 and VR 1.4.15 alike

	// offsets inside ID 26917, read from the 1.7.104 code; any other AE build is patched only if every byte below matches
	constexpr std::size_t kLockBlock = 0x57;     // mov rdi,rax / mov [rsp+0xA8],rax / mov rcx,rax / call LockDynamicData
	constexpr std::size_t kLockCall = 0x65;      // E8 rel32 -> 70950
	constexpr std::size_t kCheckBlock = 0x6A;    // ... movzx ecx,word [rdi+0x15A] / cmp ecx,ebx / jb
	constexpr std::size_t kJb = 0x80;            // 0F 82 rel32 -> epilogue
	constexpr std::size_t kUnlockBlock = 0x472;  // mov rcx,[rsp+0xA8] / call UnlockDynamicData
	constexpr std::size_t kUnlockCall = 0x47A;   // E8 rel32 -> 70952
	constexpr std::size_t kEpilogue = 0x4A5;     // mov rbx,[rsp+0xA0] ... ret

	// rdi = the BSDynamicTriShape (locked at +0x65, read at +0x77, not changed in between)
	constexpr std::array<std::uint8_t, 15> kLockBytes{
		0x48, 0x8B, 0xF8,                                // mov rdi,rax
		0x48, 0x89, 0x84, 0x24, 0xA8, 0x00, 0x00, 0x00,  // mov [rsp+0xA8],rax
		0x48, 0x8B, 0xC8,                                // mov rcx,rax
		0xE8                                             // call LockDynamicData
	};
	constexpr std::array<std::uint8_t, 24> kCheckBytes{
		0x4C, 0x8B, 0xE0,                          // mov r12,rax
		0xF3, 0x41, 0x0F, 0x59, 0x76, 0x28,        // mulss xmm6,[r14+0x28]
		0x41, 0x8B, 0x5E, 0x30,                    // mov ebx,[r14+0x30]       morph vertex count
		0x0F, 0xB7, 0x8F, 0x5A, 0x01, 0x00, 0x00,  // movzx ecx,word [rdi+0x15A] shape vertex count
		0x3B, 0xCB,                                // cmp ecx,ebx
		0x0F, 0x82                                 // jb epilogue
	};
	constexpr std::array<std::uint8_t, 9> kUnlockBytes{
		0x48, 0x8B, 0x8C, 0x24, 0xA8, 0x00, 0x00, 0x00,  // mov rcx,[rsp+0xA8]
		0xE8                                             // call UnlockDynamicData
	};
	constexpr std::array<std::uint8_t, 8> kEpilogueBytes{
		0x48, 0x8B, 0x9C, 0x24, 0xA0, 0x00, 0x00, 0x00  // mov rbx,[rsp+0xA0]
	};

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
		auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>((*path / "FaceMorphLockFix.log").string(), true);
		auto log = std::make_shared<spdlog::logger>("FaceMorphLockFix", std::move(sink));
		log->set_level(spdlog::level::info);
		log->flush_on(spdlog::level::info);
		spdlog::set_default_logger(std::move(log));
		spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] %v");
	}

	bool BytesAt(std::uintptr_t a_addr, const std::uint8_t* a_bytes, std::size_t a_count)
	{
		return std::memcmp(reinterpret_cast<const void*>(a_addr), a_bytes, a_count) == 0;
	}

	template <std::size_t N>
	bool BytesAt(std::uintptr_t a_addr, const std::array<std::uint8_t, N>& a_bytes)
	{
		return BytesAt(a_addr, a_bytes.data(), N);
	}

	// target of a call (E8) or jcc (0F 8x) whose rel32 ends at a_next
	std::uintptr_t RelTarget(std::uintptr_t a_rel32, std::uintptr_t a_next)
	{
		return a_next + *reinterpret_cast<const std::int32_t*>(a_rel32);
	}

	struct UnlockCave : Xbyak::CodeGenerator
	{
		UnlockCave(std::uintptr_t a_counter, std::uintptr_t a_unlock, std::uintptr_t a_epilogue)
		{
			// rax and rcx are free here: the epilogue restores only callee-saved registers and returns nothing.
			// rsp is 16-byte aligned at this point of 26917 (7 pushes + sub rsp,0x60), so the call keeps the ABI.
			mov(rax, a_counter);
			lock();
			inc(qword[rax]);
			mov(rcx, rdi);
			mov(rax, a_unlock);
			call(rax);
			mov(rax, a_epilogue);
			jmp(rax);
		}
	};

	// the function's code as hex, 32 bytes a line, so a player on an untested runtime can send it to us
	void LogCode(const Target& a_target, std::uintptr_t a_func, std::uintptr_t a_lockFn, std::uintptr_t a_unlockFn)
	{
		const auto base = REL::Module::get().base();
		logger::warn("code dump for the author: {} {} ID {} at +0x{:X}, lock ID {} at +0x{:X}, unlock ID {} at +0x{:X}, {} bytes:",
			a_target.runtime, REL::Module::get().version().string("."sv), a_target.applyFaceMorphID, a_func - base,
			a_target.lockDynamicDataID, a_lockFn - base, a_target.unlockDynamicDataID, a_unlockFn - base, kFunctionSize);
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

	void Install()
	{
		const auto ver = REL::Module::get().version();
		logger::info("Skyrim {}", ver.string("."sv));

		const Target& target = REL::Module::IsVR() ? kVR : REL::Module::IsAE() ? kAE : kSE;
		if (!target.tested) {
			logger::info("{} runtime: the IDs and code bytes for it come from public address data and are not tested in game yet; patched only on an exact match", target.runtime);
		}

		const auto func = REL::ID(target.applyFaceMorphID).address();
		const auto lockFn = REL::ID(target.lockDynamicDataID).address();
		const auto unlockFn = REL::ID(target.unlockDynamicDataID).address();
		const auto jb = func + kJb;
		const auto epilogue = func + kEpilogue;
		const auto jbTarget = RelTarget(jb + 2, jb + 6);

		auto checkBytes = kCheckBytes;
		std::memcpy(checkBytes.data() + 16, &target.vertexCountOffset, sizeof(target.vertexCountOffset));

		if (BytesAt(func + kCheckBlock, checkBytes) && jbTarget != epilogue &&
			(jbTarget < func || jbTarget >= func + kFunctionSize)) {
			logger::warn("not applied: the early exit in ID {} already jumps out of the function (0x{:X}); another plugin has patched this spot",
				target.applyFaceMorphID, jbTarget);
			return;
		}

		const bool lockOk = BytesAt(func + kLockBlock, kLockBytes) && RelTarget(func + kLockCall + 1, func + kLockCall + 5) == lockFn;
		const bool checkOk = BytesAt(func + kCheckBlock, checkBytes) && jbTarget == epilogue;
		const bool unlockOk = BytesAt(func + kUnlockBlock, kUnlockBytes) && RelTarget(func + kUnlockCall + 1, func + kUnlockCall + 5) == unlockFn;
		// the epilogue reads rbx back from the caller's home slot at rsp+0xA0, so the frame is 0x98 bytes and rsp is
		// 16-byte aligned in the cave below
		const bool epilogueOk = BytesAt(epilogue, kEpilogueBytes);
		if (!lockOk || !checkOk || !unlockOk || !epilogueOk) {
			logger::warn("not applied (bytes differ): ID {} at 0x{:X} is not the expected code (lock {}, check {}, unlock {}, epilogue {}), nothing patched",
				target.applyFaceMorphID, func, lockOk, checkOk, unlockOk, epilogueOk);
			LogCode(target, func, lockFn, unlockFn);
			return;
		}

		UnlockCave code(reinterpret_cast<std::uintptr_t>(&g_unlocks), unlockFn, epilogue);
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
		std::array<std::uint8_t, 6> patch{ 0x0F, 0x82 };
		const auto                  rel32 = static_cast<std::int32_t>(rel);
		std::memcpy(patch.data() + 2, &rel32, sizeof(rel32));
		if (!REL::safe_write(jb, patch.data(), patch.size(), expected)) {
			logger::warn("not applied: the write check at 0x{:X} failed, nothing patched", jb);
			return;
		}

		g_applied = true;
		logger::info("applied: ID {} +0x{:X} (early exit when the face morph has more vertices than the head mesh) now unlocks the shape first; cave at 0x{:X}",
			target.applyFaceMorphID, kJb, cave);
		if (!target.tested) {
			logger::info("{} {}: the code matched the expected pattern byte for byte; please tell the author (GitHub or Nexus) that it applied on your runtime",
				target.runtime, ver.string("."sv));
		}
	}

	void ReportCount()
	{
		const auto count = g_unlocks.load(std::memory_order_relaxed);
		if (g_applied && count != g_lastLogged) {
			logger::info("leak path taken {} time(s) since the game started; each would have left a face locked", count);
			g_lastLogged = count;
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
	SKSE::Init(a_skse, { .log = false, .trampoline = true, .trampolineSize = 64 });
	SetupLog();
	logger::info("FaceMorphLockFix {} loading", SKSE::GetPluginVersion().string("."sv));
	Install();
	if (const auto messaging = SKSE::GetMessagingInterface()) {
		messaging->RegisterListener(OnMessage);
	}
	return true;
}
