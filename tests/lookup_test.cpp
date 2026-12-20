// FaceMorphLock Fix - Copyright (C) 2026 Dopem - https://github.com/Dopem00/FaceMorphLock-Fix
// SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE and NOTICE; credit "FaceMorphLock Fix by Dopem" must be kept)
//
// Runs the plugin's runtime table and address lookup (src/Targets.h) without the game. Build and run:
//     cl /std:c++latest /EHsc /W4 /nologo tests\lookup_test.cpp /Fe:lookup_test.exe && lookup_test.exe [database.csv]
// With a path to the VR Address Library's database.csv (alandtse/skyrim_vr_address_library, columns id,sse,vr,...) it
// also checks the real file: the VR table built from it is missing 26342 (the 1.1.0 load failure) and has the two lock
// functions at the offsets the plugin uses.
#include "../src/Targets.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

namespace
{
	struct Entry
	{
		std::uint64_t id;
		std::uint64_t offset;
	};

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

	std::array<std::uint64_t, 3> Wanted(const fml::Target& a_target)
	{
		return { a_target.applyFaceMorph, a_target.lockDynamicData, a_target.unlockDynamicData };
	}

	// id -> VR offset from database.csv, the way the VR Address Library's version-1-4-15-0.csv holds it
	std::vector<Entry> LoadVRDatabase(const char* a_path)
	{
		std::vector<Entry> table;
		std::ifstream      in(a_path);
		std::string        line;
		std::getline(in, line);  // id,sse,vr,status,name
		while (std::getline(in, line)) {
			const auto c1 = line.find(',');
			const auto c2 = line.find(',', c1 + 1);
			const auto c3 = line.find(',', c2 + 1);
			if (c1 == std::string::npos || c2 == std::string::npos || c3 == std::string::npos) {
				continue;
			}
			const auto id = std::strtoull(line.substr(0, c1).c_str(), nullptr, 10);
			const auto vr = std::strtoull(line.substr(c2 + 1, c3 - c2 - 1).c_str(), nullptr, 16);
			if (vr >= 0x140000000) {
				table.push_back({ id, vr - 0x140000000 });
			}
		}
		return table;
	}
}

int main(int a_argc, char** a_argv)
{
	// 1. the table: AE and SE by ID (unchanged from 1.1.0), VR by offset
	Expect(!fml::kAE.byOffset && fml::kAE.applyFaceMorph == 26917 && fml::kAE.lockDynamicData == 70950 && fml::kAE.unlockDynamicData == 70952,
		"AE: IDs 26917 / 70950 / 70952");
	Expect(fml::kAE.vertexCountOffset == 0x15A && fml::kAE.forms.size() == 1 && fml::kAE.forms[0].jcc == 0x80 && fml::kAE.untested.empty(),
		"AE: jb at +0x80 only, vertex count +0x15A, tested");
	Expect(!fml::kSE.byOffset && fml::kSE.applyFaceMorph == 26342 && fml::kSE.lockDynamicData == 69566 && fml::kSE.unlockDynamicData == 69568,
		"SE: IDs 26342 / 69566 / 69568");
	Expect(fml::kSE.vertexCountOffset == 0x15A && fml::kSE.forms.size() == 1 && fml::kSE.forms[0].jcc == 0x85, "SE: setae+jz at +0x85 only");
	// addrlib.csv: 0x1403e5d80,0x1403d6410,26342 / 0x140cb8770,0x140c723c0,69566 / 0x140cb87d0,0x140c72420,69568
	Expect(fml::kVR.byOffset && fml::kVR.applyFaceMorph == 0x3E5D80 && fml::kVR.lockDynamicData == 0xCB8770 && fml::kVR.unlockDynamicData == 0xCB87D0,
		"VR: offsets 0x3E5D80 / 0xCB8770 / 0xCB87D0");
	Expect(fml::kVR.vertexCountOffset == 0x19A && fml::kVR.forms.size() == 2, "VR: both shapes, vertex count +0x19A");
	Expect(fml::kVRVersion == std::array<std::uint16_t, 4>{ 1, 4, 15, 0 }, "VR: offsets for 1.4.15.0");
	// 1.2.0, the notice: DebugNotification, GetDisplayFullName, GetCurrentLocation (CommonLib RELOCATION_ID(SE, AE))
	Expect(fml::kAE.notice == std::array<std::uint64_t, 3>{ 52933, 19781, 19812 }, "AE notice IDs 52933 / 19781 / 19812");
	Expect(fml::kSE.notice == std::array<std::uint64_t, 3>{ 52050, 19354, 19385 }, "SE notice IDs 52050 / 19354 / 19385");
	// database.csv: 52050,0x1408da3d0,0x140908170 / 19354,0x1402961f0,0x1402a78f0 / 19385,0x1402994f0,0x1402aabf0
	Expect(fml::kVR.notice == std::array<std::uint64_t, 3>{ 0x908170, 0x2A78F0, 0x2AABF0 }, "VR notice offsets 0x908170 / 0x2A78F0 / 0x2AABF0");

	// 2. the lookup: every ID found, with its offset
	const std::vector<Entry> se{ { 26341, 0x3D6000 }, { 26342, 0x3D6410 }, { 69566, 0xC723C0 }, { 69568, 0xC72420 }, { 70000, 0xD00000 } };
	{
		const auto f = fml::FindIDs(se, Wanted(fml::kSE));
		Expect(f[0] == 0x3D6410 && f[1] == 0xC723C0 && f[2] == 0xC72420, "SE table: all three found at their offsets");
	}
	// a table without 26342 (the VR Address Library of the player's report): 0, not a crash, the others still found
	{
		const std::vector<Entry> vr{ { 69566, 0xCB8770 }, { 69568, 0xCB87D0 } };
		const auto               f = fml::FindIDs(vr, Wanted(fml::kSE));
		Expect(f[0] == 0 && f[1] == 0xCB8770 && f[2] == 0xCB87D0, "table without 26342: 26342 -> 0, locks found");
	}
	// empty table, and an entry with offset 0 (a dense AE table marks missing IDs with 0) count as missing
	{
		const std::vector<Entry> none;
		const auto               f = fml::FindIDs(none, Wanted(fml::kAE));
		Expect(f[0] == 0 && f[1] == 0 && f[2] == 0, "empty table: nothing found");
		const std::vector<Entry> zero{ { 26917, 0 }, { 70950, 0xEFD6B0 }, { 70952, 0xEFD710 } };
		Expect(fml::FindIDs(zero, Wanted(fml::kAE))[0] == 0, "offset 0 counts as missing");
	}
	// order does not matter (REL::Offset2ID is sorted by offset, not by ID)
	{
		const std::vector<Entry> ae{ { 70952, 0xEFD710 }, { 26917, 0x437050 }, { 1, 0x1000 }, { 70950, 0xEFD6B0 } };
		const auto               f = fml::FindIDs(ae, Wanted(fml::kAE));
		Expect(f[0] == 0x437050 && f[1] == 0xEFD6B0 && f[2] == 0xEFD710, "AE table out of ID order: all three found (1.7.104 offsets)");
	}

	// 3. the real VR database, when given
	if (a_argc > 1) {
		const auto table = LoadVRDatabase(a_argv[1]);
		std::printf("database.csv: %zu VR entries\n", table.size());
		Expect(table.size() > 1000, "database.csv read");
		const auto f = fml::FindIDs(table, Wanted(fml::kSE));
		Expect(f[0] == 0, "database.csv has no 26342 (why 1.1.0 failed on VR and why VR now goes by offset)");
		Expect(f[1] == fml::kVR.lockDynamicData, "database.csv: 69566 at the VR lock offset the plugin uses");
		Expect(f[2] == fml::kVR.unlockDynamicData, "database.csv: 69568 at the VR unlock offset the plugin uses");
		const auto n = fml::FindIDs(table, fml::kSE.notice);
		Expect(n == fml::kVR.notice, "database.csv: 52050 / 19354 / 19385 at the VR notice offsets the plugin uses");
	}

	std::printf("%d passed, %d failed\n", g_passed, g_failed);
	return g_failed == 0 ? 0 : 1;
}
