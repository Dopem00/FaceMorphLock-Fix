// FaceMorphLock Fix - Copyright (C) 2026 Dopem - https://github.com/Dopem00/FaceMorphLock-Fix
// SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE and NOTICE; credit "FaceMorphLock Fix by Dopem" must be kept)
//
// Runs the plugin's byte check (src/Pattern.h) on dumped code, without the game. Build and run:
//     cl /std:c++latest /EHsc /W4 /nologo tests\match_test.cpp /Fe:match_test.exe && match_test.exe
// The dumps hold only some lines of the 0x4D0-byte function; every byte not in a dump line is unknown. Each case runs
// three times, with the unknown bytes set to 00, FF and CC: the result must be the same, which shows the check never
// reads a byte we do not know.
#include "../src/Pattern.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace
{
	// SE 1.5.97 ID 26342, from a player's FaceMorphLockFix 1.1.0 log (Nexus comment, 18 Dec 2026); the middle was trimmed
	constexpr std::uintptr_t kSEFunc = 0x140000000 + 0x3D6410;
	constexpr std::uintptr_t kSELock = 0x140000000 + 0xC723C0;
	constexpr std::uintptr_t kSEUnlock = 0x140000000 + 0xC72420;
	const char* const        kSEDump[] = {
        "+040: 00 0F 2F 35 80 CE 14 01 0F 87 57 04 00 00 48 8B 02 48 8B CA FF 50 60 48 8B F8 48 89 84 24 A8 00",
        "+060: 00 00 48 8B C8 E8 46 BF 89 00 4C 8B E0 F3 41 0F 59 76 28 41 8B 5E 30 0F B7 8F 5A 01 00 00 3B CB",
        "+080: 0F 93 C1 84 C9 0F 84 1A 04 00 00 41 8B 6E 2C 41 8B 7E 34 48 8D 4C 24 38 E8 23 1F 83 00 90 45 33",
        "+460: 33 C0 49 8B D5 48 8B 8C 24 A8 00 00 00 E8 4E BC 89 00 48 8B 8C 24 A8 00 00 00 E8 91 BB 89 00 49",
        "+480: 8B D5 48 8B 8C 24 B8 00 00 00 E8 21 D2 82 00 90 48 8D 4C 24 28 E8 E6 1B 83 00 90 48 8D 4C 24 38",
        "+4A0: E8 DB 1B 83 00 48 8B 9C 24 A0 00 00 00 0F 28 74 24 50 48 83 C4 60 41 5F 41 5E 41 5D 41 5C 5F 5E",
        "+4C0: 5D C3 CC CC CC CC CC CC CC CC CC CC CC CC CC CC",
	};

	// AE 1.7.104 ID 26917, the same lines, read from SkyrimSE.exe 1.7.104 (ID -> RVA from the Address Library)
	constexpr std::uintptr_t kAEFunc = 0x140000000 + 0x437050;
	constexpr std::uintptr_t kAELock = 0x140000000 + 0xEFD6B0;
	constexpr std::uintptr_t kAEUnlock = 0x140000000 + 0xEFD710;
	const char* const        kAEDump[] = {
        "+040: 00 0F 2F 35 90 4D 72 01 0F 87 57 04 00 00 48 8B 02 48 8B CA FF 50 60 48 8B F8 48 89 84 24 A8 00",
        "+060: 00 00 48 8B C8 E8 F6 65 AC 00 4C 8B E0 F3 41 0F 59 76 28 41 8B 5E 30 0F B7 8F 5A 01 00 00 3B CB",
        "+080: 0F 82 1F 04 00 00 41 8B 6E 2C 41 8B 7E 34 48 8D 4C 24 38 E8 18 D7 8A 00 90 45 33 FF 85 FF 74 1C",
        "+460: 33 C0 49 8B D5 48 8B 8C 24 A8 00 00 00 E8 FE 62 AC 00 48 8B 8C 24 A8 00 00 00 E8 41 62 AC 00 49",
        "+480: 8B D5 48 8B 8C 24 B8 00 00 00 E8 81 87 8A 00 90 48 8D 4C 24 28 E8 D6 D3 8A 00 90 48 8D 4C 24 38",
        "+4A0: E8 CB D3 8A 00 48 8B 9C 24 A0 00 00 00 0F 28 74 24 50 48 83 C4 60 41 5F 41 5E 41 5D 41 5C 5F 5E",
        "+4C0: 5D C3 CC CC CC CC CC CC CC CC CC CC CC CC CC CC",
	};

	// the plugin's per-runtime lists of early-exit shapes (main.cpp kAEForms / kSEForms / kVRForms)
	constexpr std::array kAEForms{ fml::kFormJb };
	constexpr std::array kSEForms{ fml::kFormSetaeJz };
	constexpr std::array kVRForms{ fml::kFormJb, fml::kFormSetaeJz };

	struct Code
	{
		std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(fml::kFunctionSize);
		std::vector<bool>         known = std::vector<bool>(fml::kFunctionSize);
	};

	template <std::size_t N>
	Code Load(const char* const (&a_lines)[N], std::uint8_t a_fill)
	{
		Code c;
		std::fill(c.bytes.begin(), c.bytes.end(), a_fill);
		for (const char* line : a_lines) {
			auto       offset = std::strtoul(line + 1, nullptr, 16);
			const char* p = line + 5;
			while (*p) {
				while (*p == ' ') {
					++p;
				}
				c.bytes[offset] = static_cast<std::uint8_t>(std::strtoul(std::string(p, 2).c_str(), nullptr, 16));
				c.known[offset] = true;
				++offset;
				p += 2;
			}
		}
		return c;
	}

	int g_failed = 0;
	int g_passed = 0;

	void Expect(bool a_ok, const std::string& a_what)
	{
		if (a_ok) {
			++g_passed;
		} else {
			++g_failed;
			std::printf("FAIL: %s\n", a_what.c_str());
		}
	}

	std::string Describe(const fml::Found& a_f)
	{
		char buf[160];
		std::snprintf(buf, sizeof(buf), "form %s, lock %d, check %d, unlock %d, epilogue %d, foreign %d",
			a_f.form ? std::string(a_f.form->name).c_str() : "-", a_f.match.lockOk, a_f.match.checkOk, a_f.match.unlockOk,
			a_f.match.epilogueOk, a_f.match.foreign);
		return buf;
	}

	struct Want
	{
		bool             lock, check, unlock, epilogue, foreign;
		const fml::CheckForm* form;  // nullptr = do not care
	};

	bool Same(const fml::Found& a_f, const Want& a_w)
	{
		return a_f.match.lockOk == a_w.lock && a_f.match.checkOk == a_w.check && a_f.match.unlockOk == a_w.unlock &&
		       a_f.match.epilogueOk == a_w.epilogue && a_f.match.foreign == a_w.foreign && (!a_w.form || (a_f.form && a_f.form->name == a_w.form->name));
	}

	// one case, with the unknown bytes as 00, FF and CC; a_edit changes the code before the check
	template <std::size_t N, class Edit>
	void Case(const char* a_name, const char* const (&a_dump)[N], std::uintptr_t a_func, std::uintptr_t a_lock, std::uintptr_t a_unlock,
		std::uint32_t a_disp, std::span<const fml::CheckForm> a_forms, const Want& a_want, Edit a_edit)
	{
		for (const std::uint8_t fill : std::array<std::uint8_t, 3>{ 0x00, 0xFF, 0xCC }) {
			auto c = Load(a_dump, fill);
			a_edit(c);
			const auto f = fml::MatchAny(c.bytes.data(), a_func, a_lock, a_unlock, a_disp, a_forms);
			char       label[256];
			std::snprintf(label, sizeof(label), "%s (unknown bytes %02X): got %s", a_name, fill, Describe(f).c_str());
			Expect(Same(f, a_want), label);
		}
	}

	template <std::size_t N>
	void Case(const char* a_name, const char* const (&a_dump)[N], std::uintptr_t a_func, std::uintptr_t a_lock, std::uintptr_t a_unlock,
		std::uint32_t a_disp, std::span<const fml::CheckForm> a_forms, const Want& a_want)
	{
		Case(a_name, a_dump, a_func, a_lock, a_unlock, a_disp, a_forms, a_want, [](Code&) {});
	}

	void SetRel32(Code& a_c, std::size_t a_at, std::uintptr_t a_func, std::uintptr_t a_target)
	{
		const auto rel = static_cast<std::int32_t>(static_cast<std::int64_t>(a_target) - static_cast<std::int64_t>(a_func + a_at + 4));
		std::memcpy(a_c.bytes.data() + a_at, &rel, sizeof(rel));
	}

	// every byte the check reads, for a form: lock block + rel32, check block + jcc rel32, unlock block + rel32, epilogue
	std::vector<std::size_t> CheckedBytes(const fml::CheckForm& a_form)
	{
		std::vector<std::size_t> at;
		for (std::size_t i = 0; i < fml::kLockBytes.size() + 4; ++i) at.push_back(fml::kLockBlock + i);
		for (std::size_t i = 0; i < a_form.bytes.size() + 4; ++i) at.push_back(fml::kCheckBlock + i);
		for (std::size_t i = 0; i < fml::kUnlockBytes.size() + 4; ++i) at.push_back(fml::kUnlockBlock + i);
		for (std::size_t i = 0; i < fml::kEpilogueBytes.size(); ++i) at.push_back(fml::kEpilogue + i);
		return at;
	}
}

int main()
{
	using fml::kFormJb;
	using fml::kFormSetaeJz;
	constexpr Want allOk{ true, true, true, true, false, nullptr };

	// 1. the player's report, reproduced: 1.1.0 tried the AE shape on SE
	Case("SE dump, AE shape only (1.1.0)", kSEDump, kSEFunc, kSELock, kSEUnlock, 0x15A, kAEForms, { true, false, true, true, false, &kFormJb });

	// 2. 1.1.1 on SE: the setae+jz shape matches, the jz goes to the epilogue
	Case("SE dump, SE shapes", kSEDump, kSEFunc, kSELock, kSEUnlock, 0x15A, kSEForms, { true, true, true, true, false, &kFormSetaeJz });
	{
		const auto c = Load(kSEDump, 0xCC);
		const auto f = fml::MatchAny(c.bytes.data(), kSEFunc, kSELock, kSEUnlock, 0x15A, kSEForms);
		Expect(f.form->jcc == 0x85, "SE: jz at +0x85");
		Expect(f.match.jccTarget == kSEFunc + 0x4A5, "SE: jz target is the epilogue +0x4A5");
		Expect(c.bytes[0x85] == 0x0F && c.bytes[0x86] == 0x84, "SE: 0F 84 at +0x85");
		// the patch keeps the opcode and only changes the rel32
		const auto p = fml::JccTo(c.bytes.data(), f.form->jcc, 0x11223344);
		Expect(p[0] == 0x0F && p[1] == 0x84 && p[2] == 0x44 && p[3] == 0x33 && p[4] == 0x22 && p[5] == 0x11, "SE: patch bytes 0F 84 + rel32");
		// the lock call goes to 69566, the normal unlock to 69568, and rdi is not written between +0x57 and the jz
		Expect(fml::RelTarget(c.bytes.data(), kSEFunc, fml::kLockCall + 1) == kSELock, "SE: +0x65 calls 69566");
		Expect(fml::RelTarget(c.bytes.data(), kSEFunc, fml::kUnlockCall + 1) == kSEUnlock, "SE: +0x47A calls 69568");
		// the other early exit (+0x48 ja, before the lock) goes to the same epilogue: nothing on the stack needs a destructor there
		Expect(c.bytes[0x48] == 0x0F && c.bytes[0x49] == 0x87 && fml::RelTarget(c.bytes.data(), kSEFunc, 0x4A) == kSEFunc + 0x4A5,
			"SE: +0x48 ja goes to +0x4A5 too");
		// the first object that needs a destructor (lea rcx,[rsp+0x38] / call) is built at +0x93, after the jz
		Expect(c.bytes[0x93] == 0x48 && c.bytes[0x94] == 0x8D && c.bytes[0x95] == 0x4C && c.bytes[0x96] == 0x24 && c.bytes[0x97] == 0x38 &&
				   c.bytes[0x98] == 0xE8,
			"SE: [rsp+0x38] built at +0x93, after the jz");
		// rdi is first written after the jz (+0x8F mov edi,[r14+0x34])
		Expect(c.bytes[0x8F] == 0x41 && c.bytes[0x90] == 0x8B && c.bytes[0x91] == 0x7E, "SE: rdi overwritten only at +0x8F");
	}

	// 3. AE 1.7.104: unchanged, the jb shape matches; the SE shape does not
	Case("AE dump, AE shapes", kAEDump, kAEFunc, kAELock, kAEUnlock, 0x15A, kAEForms, { true, true, true, true, false, &kFormJb });
	Case("AE dump, SE shapes", kAEDump, kAEFunc, kAELock, kAEUnlock, 0x15A, kSEForms, { true, false, true, true, false, &kFormSetaeJz });
	{
		const auto c = Load(kAEDump, 0xCC);
		const auto f = fml::MatchAny(c.bytes.data(), kAEFunc, kAELock, kAEUnlock, 0x15A, kAEForms);
		Expect(f.form->jcc == 0x80 && f.match.jccTarget == kAEFunc + 0x4A5, "AE: jb at +0x80 -> +0x4A5");
		const auto p = fml::JccTo(c.bytes.data(), f.form->jcc, 0x11223344);
		Expect(p[0] == 0x0F && p[1] == 0x82 && p[2] == 0x44 && p[5] == 0x11, "AE: patch bytes 0F 82 + rel32 (as 1.0.0)");
	}

	// 4. VR tries both shapes, vertex count at [rdi+0x19A]
	const auto toVR = [](Code& c) { c.bytes[0x7A] = 0x9A; };
	Case("SE-like code on VR", kSEDump, kSEFunc, kSELock, kSEUnlock, 0x19A, kVRForms, { true, true, true, true, false, &kFormSetaeJz }, toVR);
	Case("AE-like code on VR", kAEDump, kAEFunc, kAELock, kAEUnlock, 0x19A, kVRForms, { true, true, true, true, false, &kFormJb }, toVR);
	Case("SE code, VR offset 0x19A expected", kSEDump, kSEFunc, kSELock, kSEUnlock, 0x19A, kVRForms, { true, false, true, true, false, nullptr });
	Case("SE code with 0x19A, SE offset expected", kSEDump, kSEFunc, kSELock, kSEUnlock, 0x15A, kSEForms, { true, false, true, true, false, nullptr }, toVR);

	// 5. wrong addresses (a wrong ID would show here): the call targets do not match
	Case("SE dump, AE addresses", kSEDump, kSEFunc, kAELock, kAEUnlock, 0x15A, kSEForms, { false, true, false, true, false, nullptr });
	Case("SE dump at another address", kSEDump, kSEFunc + 0x10, kSELock, kSEUnlock, 0x15A, kSEForms, { false, true, false, true, false, nullptr });

	// 6. already patched by someone else: jz goes out of the function -> foreign, nothing written
	Case("SE, jz already points out", kSEDump, kSEFunc, kSELock, kSEUnlock, 0x15A, kSEForms, { true, false, true, true, true, &kFormSetaeJz },
		[](Code& c) { SetRel32(c, 0x87, kSEFunc, 0x7FF700001000); });
	Case("AE, jb already points out", kAEDump, kAEFunc, kAELock, kAEUnlock, 0x15A, kAEForms, { true, false, true, true, true, &kFormJb },
		[](Code& c) { SetRel32(c, 0x82, kAEFunc, 0x7FF700001000); });
	// jz into the function but not the epilogue: not ours to touch, not foreign either
	Case("SE, jz to +0x4A0", kSEDump, kSEFunc, kSELock, kSEUnlock, 0x15A, kSEForms, { true, false, true, true, false, nullptr },
		[](Code& c) { SetRel32(c, 0x87, kSEFunc, kSEFunc + 0x4A0); });
	// jz to the last byte of the function / one past it
	Case("SE, jz to +0x4CF", kSEDump, kSEFunc, kSELock, kSEUnlock, 0x15A, kSEForms, { true, false, true, true, false, nullptr },
		[](Code& c) { SetRel32(c, 0x87, kSEFunc, kSEFunc + 0x4CF); });
	Case("SE, jz to +0x4D0", kSEDump, kSEFunc, kSELock, kSEUnlock, 0x15A, kSEForms, { true, false, true, true, true, nullptr },
		[](Code& c) { SetRel32(c, 0x87, kSEFunc, kSEFunc + 0x4D0); });

	// 7. every checked byte matters: flipping any one of them stops the patch
	for (const auto* form : { &kFormJb, &kFormSetaeJz }) {
		const bool se = form == &kFormSetaeJz;
		int        stopped = 0;
		const auto at = CheckedBytes(*form);
		for (const auto i : at) {
			auto c = Load(se ? kSEDump : kAEDump, 0xCC);
			Expect(c.known[i], std::string("checked byte is in the dump: +") + std::to_string(i));
			c.bytes[i] ^= 0x01;
			const auto f = se ? fml::MatchAny(c.bytes.data(), kSEFunc, kSELock, kSEUnlock, 0x15A, kSEForms) :
			                    fml::MatchAny(c.bytes.data(), kAEFunc, kAELock, kAEUnlock, 0x15A, kAEForms);
			if (!f.match.ok()) {
				++stopped;
			} else {
				Expect(false, std::string(se ? "SE" : "AE") + ": flipping checked byte +" + std::to_string(i) + " still patches");
			}
		}
		Expect(stopped == static_cast<int>(at.size()), std::string(se ? "SE" : "AE") + ": every checked byte flip stops the patch");
		std::printf("%s: %zu checked bytes, each flip stops the patch: %s\n", se ? "SE setae+jz" : "AE jb", at.size(),
			stopped == static_cast<int>(at.size()) ? "yes" : "NO");

		// and flipping any known byte that is not checked changes nothing
		int still = 0, other = 0;
		for (std::size_t i = 0; i < fml::kFunctionSize; ++i) {
			auto c = Load(se ? kSEDump : kAEDump, 0xCC);
			if (!c.known[i] || std::find(at.begin(), at.end(), i) != at.end()) {
				continue;
			}
			++other;
			c.bytes[i] ^= 0xFF;
			const auto f = se ? fml::MatchAny(c.bytes.data(), kSEFunc, kSELock, kSEUnlock, 0x15A, kSEForms) :
			                    fml::MatchAny(c.bytes.data(), kAEFunc, kAELock, kAEUnlock, 0x15A, kAEForms);
			still += f.match.ok() ? 1 : 0;
		}
		Expect(still == other, std::string(se ? "SE" : "AE") + ": unchecked known bytes do not change the result");
	}

	std::printf("%d passed, %d failed\n", g_passed, g_failed);
	return g_failed == 0 ? 0 : 1;
}
