// FaceMorphLock Fix - Copyright (C) 2026 Dopem - https://github.com/Dopem00/FaceMorphLock-Fix
// SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE and NOTICE; credit "FaceMorphLock Fix by Dopem" must be kept)
#pragma once
// The byte check, kept free of CommonLib so tests/match_test.cpp can run it on dumped code. Reads only the bytes below.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>

namespace fml
{
	constexpr std::size_t kFunctionSize = 0x4D0;  // AE 1.6.318 / 1.7.104, SE 1.5.97 and VR 1.4.15 alike

	// offsets inside the face morph function, the same on AE 1.7.104 and SE 1.5.97 (player's dump)
	constexpr std::size_t kLockBlock = 0x57;     // mov rdi,rax / mov [rsp+0xA8],rax / mov rcx,rax / call LockDynamicData
	constexpr std::size_t kLockCall = 0x65;      // E8 rel32 -> lock
	constexpr std::size_t kCheckBlock = 0x6A;    // ... movzx ecx,word [rdi+0x15A] / cmp ecx,ebx / early exit
	constexpr std::size_t kVertexDisp = 16;      // movzx disp32, from kCheckBlock
	constexpr std::size_t kUnlockBlock = 0x472;  // mov rcx,[rsp+0xA8] / call UnlockDynamicData
	constexpr std::size_t kUnlockCall = 0x47A;   // E8 rel32 -> unlock
	constexpr std::size_t kEpilogue = 0x4A5;     // mov rbx,[rsp+0xA0] ... ret

	// rdi = the BSDynamicTriShape (locked at +0x65, read at +0x77, not changed up to the early exit)
	constexpr std::array<std::uint8_t, 15> kLockBytes{
		0x48, 0x8B, 0xF8,                                // mov rdi,rax
		0x48, 0x89, 0x84, 0x24, 0xA8, 0x00, 0x00, 0x00,  // mov [rsp+0xA8],rax
		0x48, 0x8B, 0xC8,                                // mov rcx,rax
		0xE8                                             // call LockDynamicData
	};
	// AE: the early exit is one jb
	constexpr std::array<std::uint8_t, 24> kCheckJb{
		0x4C, 0x8B, 0xE0,                          // mov r12,rax
		0xF3, 0x41, 0x0F, 0x59, 0x76, 0x28,        // mulss xmm6,[r14+0x28]
		0x41, 0x8B, 0x5E, 0x30,                    // mov ebx,[r14+0x30]       morph vertex count
		0x0F, 0xB7, 0x8F, 0x5A, 0x01, 0x00, 0x00,  // movzx ecx,word [rdi+0x15A] shape vertex count
		0x3B, 0xCB,                                // cmp ecx,ebx
		0x0F, 0x82                                 // +0x80 jb epilogue
	};
	// SE 1.5.97: the same check as a bool, then jz (from a player's dump of SE ID 26342)
	constexpr std::array<std::uint8_t, 29> kCheckSetaeJz{
		0x4C, 0x8B, 0xE0,                          // mov r12,rax
		0xF3, 0x41, 0x0F, 0x59, 0x76, 0x28,        // mulss xmm6,[r14+0x28]
		0x41, 0x8B, 0x5E, 0x30,                    // mov ebx,[r14+0x30]       morph vertex count
		0x0F, 0xB7, 0x8F, 0x5A, 0x01, 0x00, 0x00,  // movzx ecx,word [rdi+0x15A] shape vertex count
		0x3B, 0xCB,                                // cmp ecx,ebx
		0x0F, 0x93, 0xC1,                          // setae cl                 cl = shape >= morph
		0x84, 0xC9,                                // test cl,cl
		0x0F, 0x84                                 // +0x85 jz epilogue        taken when shape < morph
	};
	constexpr std::array<std::uint8_t, 9> kUnlockBytes{
		0x48, 0x8B, 0x8C, 0x24, 0xA8, 0x00, 0x00, 0x00,  // mov rcx,[rsp+0xA8]
		0xE8                                             // call UnlockDynamicData
	};
	constexpr std::array<std::uint8_t, 8> kEpilogueBytes{
		0x48, 0x8B, 0x9C, 0x24, 0xA0, 0x00, 0x00, 0x00  // mov rbx,[rsp+0xA0]
	};

	// one shape of the early exit: the check bytes from kCheckBlock, ending in the 0F 8x of a jcc rel32
	struct CheckForm
	{
		std::string_view              name;
		std::span<const std::uint8_t> bytes;
		std::size_t                   jcc;  // offset of the jcc in the function
	};
	constexpr CheckForm kFormJb{ "jb", kCheckJb, kCheckBlock + kCheckJb.size() - 2 };
	constexpr CheckForm kFormSetaeJz{ "setae+jz", kCheckSetaeJz, kCheckBlock + kCheckSetaeJz.size() - 2 };
	static_assert(kFormJb.jcc == 0x80 && kFormSetaeJz.jcc == 0x85);

	struct Match
	{
		bool          lockOk{ false };
		bool          checkOk{ false };       // check bytes and the jcc goes to the epilogue
		bool          unlockOk{ false };
		bool          epilogueOk{ false };
		bool          foreign{ false };       // check bytes match but the jcc leaves the function: someone patched it
		std::uintptr_t jccTarget{ 0 };
		bool          ok() const { return lockOk && checkOk && unlockOk && epilogueOk; }
	};

	// a_code = the function's bytes (the function itself in game, a dump in the tests), a_func = its address
	inline std::uintptr_t RelTarget(const std::uint8_t* a_code, std::uintptr_t a_func, std::size_t a_rel32)
	{
		std::int32_t rel;
		std::memcpy(&rel, a_code + a_rel32, sizeof(rel));
		return a_func + a_rel32 + 4 + rel;
	}

	inline bool BytesAt(const std::uint8_t* a_code, std::size_t a_offset, std::span<const std::uint8_t> a_bytes)
	{
		return std::memcmp(a_code + a_offset, a_bytes.data(), a_bytes.size()) == 0;
	}

	inline Match MatchForm(const std::uint8_t* a_code, std::uintptr_t a_func, std::uintptr_t a_lockFn, std::uintptr_t a_unlockFn,
		std::uint32_t a_vertexCountOffset, const CheckForm& a_form)
	{
		std::array<std::uint8_t, 32> check{};
		std::memcpy(check.data(), a_form.bytes.data(), a_form.bytes.size());
		std::memcpy(check.data() + kVertexDisp, &a_vertexCountOffset, sizeof(a_vertexCountOffset));
		const std::span<const std::uint8_t> checkBytes{ check.data(), a_form.bytes.size() };

		Match m;
		m.jccTarget = RelTarget(a_code, a_func, a_form.jcc + 2);
		const bool checkBytesOk = BytesAt(a_code, kCheckBlock, checkBytes);
		const auto epilogue = a_func + kEpilogue;
		m.foreign = checkBytesOk && m.jccTarget != epilogue && (m.jccTarget < a_func || m.jccTarget >= a_func + kFunctionSize);
		m.lockOk = BytesAt(a_code, kLockBlock, kLockBytes) && RelTarget(a_code, a_func, kLockCall + 1) == a_lockFn;
		m.checkOk = checkBytesOk && m.jccTarget == epilogue;
		m.unlockOk = BytesAt(a_code, kUnlockBlock, kUnlockBytes) && RelTarget(a_code, a_func, kUnlockCall + 1) == a_unlockFn;
		// the epilogue reads rbx back from the caller's home slot at rsp+0xA0, so the frame is 0x98 bytes and rsp is
		// 16-byte aligned at the early exit
		m.epilogueOk = BytesAt(a_code, kEpilogue, kEpilogueBytes);
		return m;
	}

	// the first shape of the early exit whose check bytes are there (or that someone already patched); with none, the
	// last one's result, for the log
	struct Found
	{
		const CheckForm* form{ nullptr };
		Match            match;
	};
	inline Found MatchAny(const std::uint8_t* a_code, std::uintptr_t a_func, std::uintptr_t a_lockFn, std::uintptr_t a_unlockFn,
		std::uint32_t a_vertexCountOffset, std::span<const CheckForm> a_forms)
	{
		Found found;
		for (const auto& form : a_forms) {
			found.form = &form;
			found.match = MatchForm(a_code, a_func, a_lockFn, a_unlockFn, a_vertexCountOffset, form);
			if (found.match.checkOk || found.match.foreign) {
				break;
			}
		}
		return found;
	}

	// the 6 bytes that send the early exit to the cave instead: the same jcc opcode, a new rel32
	inline std::array<std::uint8_t, 6> JccTo(const std::uint8_t* a_code, std::size_t a_jcc, std::int32_t a_rel32)
	{
		std::array<std::uint8_t, 6> patch{ a_code[a_jcc], a_code[a_jcc + 1] };
		std::memcpy(patch.data() + 2, &a_rel32, sizeof(a_rel32));
		return patch;
	}
}
