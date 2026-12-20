// FaceMorphLock Fix - Copyright (C) 2026 Dopem - https://github.com/Dopem00/FaceMorphLock-Fix
// SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE and NOTICE; credit "FaceMorphLock Fix by Dopem" must be kept)
#pragma once
// Data/SKSE/Plugins/FaceMorphLockFix.ini, kept free of CommonLib so tests/settings_test.cpp can read it. The file is
// optional and not in the download (a mod manager update would overwrite a player's edit): missing, or a key missing or
// not understood, means the default. The repo's FaceMorphLockFix.ini is the sample the README points to.
#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <istream>
#include <string>
#include <string_view>

namespace fml
{
	struct Settings
	{
		bool          notify{ true };       // bNotify: the on-screen notice; the log line is always written
		std::uint32_t notifyPerNpc{ 1 };    // iNotifyPerNpc: notices per NPC per game session (0 = none)
	};

	inline std::string_view Trim(std::string_view a_text)
	{
		const auto first = a_text.find_first_not_of(" \t\r\n");
		if (first == std::string_view::npos) {
			return {};
		}
		return a_text.substr(first, a_text.find_last_not_of(" \t\r\n") - first + 1);
	}

	inline bool EqualNoCase(std::string_view a_left, std::string_view a_right)
	{
		return a_left.size() == a_right.size() &&
		       std::equal(a_left.begin(), a_left.end(), a_right.begin(), [](char a, char b) {
				   return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
			   });
	}

	// [Section] lines are allowed and ignored; ; and # start a comment
	inline Settings ReadSettings(std::istream& a_in)
	{
		Settings    settings;
		std::string line;
		while (std::getline(a_in, line)) {
			std::string_view text{ line };
			if (const auto comment = text.find_first_of(";#"); comment != std::string_view::npos) {
				text = text.substr(0, comment);
			}
			const auto eq = text.find('=');
			if (eq == std::string_view::npos) {
				continue;
			}
			const auto key = Trim(text.substr(0, eq));
			const auto value = Trim(text.substr(eq + 1));
			if (EqualNoCase(key, "bNotify")) {
				if (EqualNoCase(value, "true") || value == "1") {
					settings.notify = true;
				} else if (EqualNoCase(value, "false") || value == "0") {
					settings.notify = false;
				}
			} else if (EqualNoCase(key, "iNotifyPerNpc")) {
				std::uint32_t n{};
				const auto [end, ec] = std::from_chars(value.data(), value.data() + value.size(), n);
				if (ec == std::errc{} && end == value.data() + value.size()) {
					settings.notifyPerNpc = n;
				}
			}
		}
		return settings;
	}
}
