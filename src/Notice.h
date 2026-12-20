// FaceMorphLock Fix - Copyright (C) 2026 Dopem - https://github.com/Dopem00/FaceMorphLock-Fix
// SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE and NOTICE; credit "FaceMorphLock Fix by Dopem" must be kept)
#pragma once
// 1.2.0: who the fix stepped in for. The cave calls Record() each time the leak path is taken; the NPC, the place, the
// head part and the plugins go to the log, with an on-screen notice per NPC (FaceMorphLockFix.ini).

namespace fml::notice
{
	// a_functions: the game's DebugNotification, TESObjectREFR::GetDisplayFullName and GetCurrentLocation (0 = not found)
	void Init(std::uint32_t a_vertexCountOffset, const std::array<std::uintptr_t, 3>& a_functions);

	// from the cave, on the job thread that ran the morph: a_shape = the BSDynamicTriShape, a_morphVertices = the
	// morph's vertex count (ebx). Never throws.
	void Record(RE::NiAVObject* a_shape, std::uint32_t a_morphVertices) noexcept;

	// one log line per NPC and head part with the times the leak path was taken for it (on new game, load and save)
	void LogCounts();
}
