// FaceMorphLock Fix - Copyright (C) 2026 Dopem - https://github.com/Dopem00/FaceMorphLock-Fix
// SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE and NOTICE; credit "FaceMorphLock Fix by Dopem" must be kept)
//
// Runs the FaceMorphLockFix.ini reader (src/Settings.h) without the game. Build and run:
//     cl /std:c++latest /EHsc /W4 /nologo tests\settings_test.cpp /Fe:settings_test.exe && settings_test.exe
#include "../src/Settings.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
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

	fml::Settings Read(const char* a_text)
	{
		std::istringstream in(a_text);
		return fml::ReadSettings(in);
	}
}

int main()
{
	const fml::Settings defaults;
	Expect(defaults.notify && defaults.notifyPerNpc == 1, "defaults: notice on, once per NPC");
	{
		const auto s = Read("");
		Expect(s.notify && s.notifyPerNpc == 1, "empty file: defaults");
	}
	{
		const auto s = Read("[Notice]\r\nbNotify=false\r\niNotifyPerNpc=3\r\n");
		Expect(!s.notify && s.notifyPerNpc == 3, "section, CRLF: both read");
	}
	{
		const auto s = Read("  bnotify = 0 ; off\n INOTIFYPERNPC = 0 # none\n");
		Expect(!s.notify && s.notifyPerNpc == 0, "case, spaces, comments, 0");
	}
	{
		const auto s = Read("bNotify=yes\niNotifyPerNpc=-2\niNotifyPerNpc=2x\n");
		Expect(s.notify && s.notifyPerNpc == 1, "values not understood keep the defaults");
	}
	{
		const auto s = Read("; bNotify=false\nsomething=else\nbNotify\n");
		Expect(s.notify && s.notifyPerNpc == 1, "commented key, unknown key, no '=': defaults");
	}
	{
		const auto s = Read("bNotify=FALSE\nbNotify=true\n");
		Expect(s.notify, "the last line wins");
	}
	// the repo's sample ini (not in the download since 1.2.1): the defaults, so copying it changes nothing
	{
		std::ifstream in(std::filesystem::path(__FILE__).parent_path() / ".." / "FaceMorphLockFix.ini");
		Expect(static_cast<bool>(in), "the sample ini is there");
		const auto s = fml::ReadSettings(in);
		Expect(s.notify && s.notifyPerNpc == 1, "the sample ini: bNotify=true, iNotifyPerNpc=1");
	}
	std::printf("%d passed, %d failed\n", g_passed, g_failed);
	return g_failed == 0 ? 0 : 1;
}
