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

namespace
{
	// AE (1.6.x / 1.7.x) Address Library IDs
	constexpr std::uint64_t kApplyFaceMorphID = 26917;
	constexpr std::uint64_t kLockDynamicDataID = 70950;
	constexpr std::uint64_t kUnlockDynamicDataID = 70952;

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

	void Install()
	{
		const auto ver = REL::Module::get().version();
		logger::info("Skyrim {}", ver.string("."sv));

		if (!REL::Module::IsAE()) {
			logger::warn("not applied: this runtime is not supported yet (only AE 1.6.x / 1.7.x addresses are known), nothing patched");
			return;
		}

		const auto func = REL::ID(kApplyFaceMorphID).address();
		const auto lockFn = REL::ID(kLockDynamicDataID).address();
		const auto unlockFn = REL::ID(kUnlockDynamicDataID).address();
		const auto jb = func + kJb;
		const auto epilogue = func + kEpilogue;
		const auto jbTarget = RelTarget(jb + 2, jb + 6);

		if (BytesAt(func + kCheckBlock, kCheckBytes) && jbTarget != epilogue &&
			(jbTarget < func || jbTarget >= func + 0x4D0)) {
			logger::warn("not applied: the early exit in ID {} already jumps out of the function (0x{:X}); another plugin has patched this spot",
				kApplyFaceMorphID, jbTarget);
			return;
		}

		const bool lockOk = BytesAt(func + kLockBlock, kLockBytes) && RelTarget(func + kLockCall + 1, func + kLockCall + 5) == lockFn;
		const bool checkOk = BytesAt(func + kCheckBlock, kCheckBytes) && jbTarget == epilogue;
		const bool unlockOk = BytesAt(func + kUnlockBlock, kUnlockBytes) && RelTarget(func + kUnlockCall + 1, func + kUnlockCall + 5) == unlockFn;
		const bool epilogueOk = BytesAt(epilogue, kEpilogueBytes);
		if (!lockOk || !checkOk || !unlockOk || !epilogueOk) {
			logger::warn("not applied (bytes differ): ID {} at 0x{:X} is not the expected code (lock {}, check {}, unlock {}, epilogue {}), nothing patched",
				kApplyFaceMorphID, func, lockOk, checkOk, unlockOk, epilogueOk);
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
			kApplyFaceMorphID, kJb, cave);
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
