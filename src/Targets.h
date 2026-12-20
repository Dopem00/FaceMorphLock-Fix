// FaceMorphLock Fix - Copyright (C) 2026 Dopem - https://github.com/Dopem00/FaceMorphLock-Fix
// SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE and NOTICE; credit "FaceMorphLock Fix by Dopem" must be kept)
#pragma once
// The runtimes the plugin knows and where their three functions are, kept free of CommonLib so the tests can read them.
#include "Pattern.h"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace fml
{
	struct Target
	{
		std::string_view                runtime;
		bool                            byOffset;             // false: the three below are Address Library IDs; true: offsets from the image base
		std::uint64_t                   applyFaceMorph;
		std::uint64_t                   lockDynamicData;
		std::uint64_t                   unlockDynamicData;
		std::uint32_t                   vertexCountOffset;    // BSTriShape vertex count, read by movzx ecx,word [rdi+disp32]
		std::span<const CheckForm>      forms;                // shapes of the early exit this runtime may have
		std::string_view                untested;             // logged on load when not tested in game, empty when tested
		// 1.2.0, for the notice only (optional: a missing one turns that part off, never the fix): the game's
		// DebugNotification, TESObjectREFR::GetDisplayFullName and TESObjectREFR::GetCurrentLocation, as IDs or offsets
		// like the three above (CommonLib's RELOCATION_IDs; VR from the VR Address Library's database.csv)
		std::array<std::uint64_t, 3>    notice;
	};

	inline constexpr std::array kAEForms{ kFormJb };
	inline constexpr std::array kSEForms{ kFormSetaeJz };
	// VR code not seen yet: either shape, with the vertex count 0x40 later
	inline constexpr std::array kVRForms{ kFormJb, kFormSetaeJz };

	// AE (1.6.x / 1.7.x) Address Library IDs
	inline constexpr Target kAE{ "AE", false, 26917, 70950, 70952, 0x15A, kAEForms, "", { 52933, 19781, 19812 } };
	// SE 1.5.97 IDs
	inline constexpr Target kSE{ "SE", false, 26342, 69566, 69568, 0x15A, kSEForms,
		"SE runtime: the code pattern for it comes from a player's code dump of 1.5.97 and is not tested in game yet; patched only on an exact match",
		{ 52050, 19354, 19385 } };
	// VR 1.4.15 by offset: SE ID 26342 is not in the released VR Address Library (database.csv in
	// alandtse/skyrim_vr_address_library), so REL::ID(26342) ended the game on load in 1.1.0. The offsets are that repo's
	// addrlib.csv rows for SE 26342 / 69566 / 69568 (VR 0x1403E5D80 / 0x140CB8770 / 0x140CB87D0); database.csv has the
	// same two lock rows. VR has one build, so fixed offsets need no lookup and cannot fail to load.
	inline constexpr Target kVR{ "VR", true, 0x3E5D80, 0xCB8770, 0xCB87D0, 0x19A, kVRForms,
		"VR runtime: the offsets and code bytes for it come from public address data (the VR Address Library's addrlib.csv) and are not tested in game yet; patched only on an exact match",
		{ 0x908170, 0x2A78F0, 0x2AABF0 } };  // database.csv rows 52050 / 19354 / 19385
	inline constexpr std::array<std::uint16_t, 4> kVRVersion{ 1, 4, 15, 0 };  // the only build kVR's offsets are for

	// Looks the IDs up in the loaded address library without CommonLib's fatal path: REL::ID::address() ends the game
	// with "Failed to find the id within the address library" when an ID is missing. a_table: entries with .id and
	// .offset (REL::Offset2ID in game, a list in the tests). Returns each ID's offset, 0 for an ID not in the table.
	template <class Table, std::size_t N>
	std::array<std::uint64_t, N> FindIDs(const Table& a_table, const std::array<std::uint64_t, N>& a_ids)
	{
		std::array<std::uint64_t, N> found{};
		for (const auto& entry : a_table) {
			for (std::size_t i = 0; i < N; ++i) {
				if (entry.id == a_ids[i] && entry.offset != 0) {
					found[i] = entry.offset;
				}
			}
		}
		return found;
	}
}
