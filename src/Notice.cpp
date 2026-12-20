// FaceMorphLock Fix - Copyright (C) 2026 Dopem - https://github.com/Dopem00/FaceMorphLock-Fix
// SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE and NOTICE; credit "FaceMorphLock Fix by Dopem" must be kept)
#include "PCH.h"
#include "Notice.h"
#include "Settings.h"

// Who the fix stepped in for (1.2.0; the idea is Afeiteng's, on Nexus).
//
// At the early exit of the face morph function (AE 26917 / SE 26342 / VR +0x3E5D80) the byte check has proven, on
// every runtime: rdi = the BSDynamicTriShape the function locked (+0x57: mov rdi,rax ... call LockDynamicData; nothing
// writes rdi up to the jump; rax comes from rdx->AsDynamicTriShape(), NiObject vfunc 0x0C at [rax+0x60], +0x4E in the
// AE and SE code) and ebx = the morph's vertex count (+0x73: mov ebx,[r14+0x30]). The cave passes both to Record()
// after the unlock.
//
// The owner: the shape sits in the actor's BSFaceGenNiNode, which hangs under the actor's 3D root, and that root's
// NiAVObject user data is the actor (TESObjectREFR). Record() walks the parents to the first user data, the way
// CommonLib's NiAVObject::GetUserData does, at +0xF8 on SE / AE and +0x110 on VR (REL::RelocateMember picks it).
// The shape is named after its head part's EditorID (the FaceGen and head part meshes are built that way), so the main
// thread finds the head part among the NPC's (and its face template's and race's) head parts by that name.
//
// Record() runs on the job thread, still inside the face morph function, where the shape, its face node and the actor
// are alive: it reads only plain fields (guarded), takes one reference on the actor and queues the rest as an SKSE task.
// Names, cell, location, head part and plugins are read on the main thread. Each actor + head part is reported once per
// game session; every time is counted. The three game functions it calls are looked up like the fix's own (no Address
// Library ID can end the game); a missing one only drops that detail.

namespace fml::notice
{
	namespace
	{
		using ShowHUDMessage_t = void (*)(const char* a_text, const char* a_sound, bool a_cancelIfQueued);
		using GetDisplayFullName_t = const char* (*)(RE::TESObjectREFR* a_ref);
		using GetCurrentLocation_t = RE::BGSLocation* (*)(const RE::TESObjectREFR* a_ref);

		constexpr std::size_t kMaxReported = 512;  // actor + head part pairs kept for the counts; more are counted in total only

		ShowHUDMessage_t     g_showHUDMessage{ nullptr };
		GetDisplayFullName_t g_getDisplayFullName{ nullptr };
		GetCurrentLocation_t g_getCurrentLocation{ nullptr };
		std::uint32_t        g_vertexCountOffset{ 0 };
		Settings             g_settings;

		struct Seen
		{
			std::uint64_t count{ 0 };
			std::uint64_t logged{ 0 };
			std::string   label;  // set on the main thread once resolved
		};

		std::mutex                                  g_lock;  // g_seen
		std::unordered_map<std::uint64_t, Seen>     g_seen;
		std::uint64_t                               g_unlisted{ 0 };
		std::uint64_t                               g_unlistedLogged{ 0 };
		std::unordered_map<RE::FormID, std::uint32_t> g_notices;  // main thread only
		std::uint32_t                               g_reports{ 0 };  // main thread only

		// plain fields read on the job thread
		struct Raw
		{
			RE::TESObjectREFR* ref{ nullptr };
			RE::FormID         formID{ 0 };
			std::uint32_t      shapeVertices{ 0 };
			char               part[128]{};
		};

		bool ReadRaw(RE::NiAVObject* a_shape, Raw& a_out) noexcept
		{
			__try {
				if (const char* name = a_shape->name.c_str()) {
					strncpy_s(a_out.part, name, _TRUNCATE);
				}
				a_out.shapeVertices = *reinterpret_cast<const std::uint16_t*>(reinterpret_cast<std::uintptr_t>(a_shape) + g_vertexCountOffset);
				const RE::NiAVObject* node = a_shape;
				for (int depth = 0; node && depth < 32; ++depth) {
					if (const auto ref = REL::RelocateMember<RE::TESObjectREFR*>(node, 0x0F8, 0x110)) {
						a_out.ref = ref;
						a_out.formID = ref->formID;
						break;
					}
					node = node->parent;
				}
				return true;
			} __except (EXCEPTION_EXECUTE_HANDLER) {
				return false;
			}
		}

		std::uint64_t KeyOf(RE::FormID a_formID, std::string_view a_part)
		{
			std::uint32_t hash = 2166136261u;  // FNV-1a, case-insensitive like EditorIDs
			for (const char c : a_part) {
				hash = (hash ^ static_cast<std::uint8_t>(std::tolower(static_cast<unsigned char>(c)))) * 16777619u;
			}
			return (static_cast<std::uint64_t>(a_formID) << 32) | hash;
		}

		std::string Text(const char* a_text)
		{
			return a_text && *a_text ? std::string(a_text) : std::string();
		}

		std::string FileName(const RE::TESForm* a_form, std::int32_t a_index)
		{
			const auto file = a_form ? a_form->GetFile(a_index) : nullptr;
			return file ? std::string(file->GetFilename()) : "(no plugin: made in game)"s;
		}

		// "A.esp > B.esp > C.esp", the plugins that hold the record, in load order (the last one wins)
		std::string FileChain(const RE::TESForm* a_form)
		{
			const auto files = a_form ? a_form->sourceFiles.array : nullptr;
			if (!files || files->empty()) {
				return "(no plugin: made in game)";
			}
			std::string chain;
			for (const auto file : *files) {
				if (!chain.empty()) {
					chain += " > ";
				}
				chain += file ? std::string(file->GetFilename()) : "?"s;
			}
			return chain;
		}

		std::string FormLabel(const RE::TESForm* a_form)
		{
			if (!a_form) {
				return "none";
			}
			const auto editorID = Text(a_form->GetFormEditorID());
			return editorID.empty() ? std::format("{:08X}", a_form->GetFormID()) : std::format("{:08X} {}", a_form->GetFormID(), editorID);
		}

		std::string_view PartType(const RE::BGSHeadPart* a_part)
		{
			using Type = RE::BGSHeadPart::HeadPartType;
			switch (a_part->type.get()) {
			case Type::kMisc:
				return "misc";
			case Type::kFace:
				return "face";
			case Type::kEyes:
				return "eyes";
			case Type::kHair:
				return "hair";
			case Type::kFacialHair:
				return "facial hair";
			case Type::kScar:
				return "scar";
			case Type::kEyebrows:
				return "eyebrows";
			default:
				return "unknown";
			}
		}

		const RE::BGSHeadPart* FindPart(const RE::BGSHeadPart* a_part, std::string_view a_name, int a_depth)
		{
			if (!a_part || a_depth > 4) {
				return nullptr;
			}
			if (EqualNoCase(Text(a_part->formEditorID.c_str()), a_name)) {
				return a_part;
			}
			for (const auto extra : a_part->extraParts) {
				if (const auto found = FindPart(extra, a_name, a_depth + 1)) {
					return found;
				}
			}
			return nullptr;
		}

		// the head part named like the shape: the NPC's own, its face template's, then its race's defaults
		const RE::BGSHeadPart* FindHeadPart(RE::TESNPC* a_npc, std::string_view a_name, std::string& a_from)
		{
			if (a_name.empty()) {
				return nullptr;
			}
			int depth = 0;
			for (auto npc = a_npc; npc && depth < 16; npc = npc->faceNPC, ++depth) {
				if (npc->headParts) {
					for (std::int8_t i = 0; i < npc->numHeadParts; ++i) {
						if (const auto found = FindPart(npc->headParts[i], a_name, 0)) {
							a_from = npc == a_npc ? "the NPC's head parts" : std::format("the head parts of its face template {}", FormLabel(npc));
							return found;
						}
					}
				}
			}
			const auto race = a_npc->race;
			const auto face = race ? race->faceRelatedData[a_npc->IsFemale() ? RE::SEXES::kFemale : RE::SEXES::kMale] : nullptr;
			if (face && face->headParts) {
				for (const auto part : *face->headParts) {
					if (const auto found = FindPart(part, a_name, 0)) {
						a_from = std::format("the race's default head parts ({})", FormLabel(race));
						return found;
					}
				}
			}
			return nullptr;
		}

		std::string PlaceOf(RE::TESObjectREFR* a_ref, std::string& a_short)
		{
			std::string place;
			const auto  cell = a_ref->GetParentCell();
			if (cell) {
				const auto name = Text(cell->GetFullName());
				place = std::format("cell '{}' ({})", name, FormLabel(cell));
				a_short = name;
			} else {
				place = "no cell";
			}
			if (g_getCurrentLocation) {
				if (const auto location = g_getCurrentLocation(a_ref)) {
					const auto name = Text(location->GetFullName());
					place += std::format(", location '{}' ({})", name, FormLabel(location));
					if (!name.empty()) {
						a_short = name;
					}
				}
			}
			const auto pos = a_ref->GetPosition();
			place += std::format(", at {:.0f} {:.0f} {:.0f}", pos.x, pos.y, pos.z);
			return place;
		}

		struct Event
		{
			RE::NiPointer<RE::TESObjectREFR> ref;
			Raw                              raw;
			std::uint32_t                    morphVertices{ 0 };
			std::uint64_t                    key{ 0 };
		};

		void Report(const Event& a_event)
		{
			const auto& raw = a_event.raw;
			const auto  part = std::string_view{ raw.part };
			const auto  number = ++g_reports;
			const auto  sizes = std::format("the head mesh has {} vertices, the morph {}", raw.shapeVertices, a_event.morphVertices);
			const auto  ref = a_event.ref.get();
			if (!ref) {
				logger::warn("face data mismatch #{}: head part shape '{}' ({}); no actor found above this shape (a menu or preview head?)",
					number, part, sizes);
				std::scoped_lock lock(g_lock);
				g_seen[a_event.key].label = std::format("(no actor) '{}'", part);
				return;
			}

			std::string name = g_getDisplayFullName ? Text(g_getDisplayFullName(ref)) : std::string();
			const auto  base = ref->GetBaseObject();
			const auto  npc = base ? base->As<RE::TESNPC>() : nullptr;
			if (name.empty() && npc) {
				name = Text(npc->GetFullName());
			}
			if (name.empty()) {
				name = "(no name)";
			}
			std::string where;
			const auto  place = PlaceOf(ref, where);

			logger::warn("face data mismatch #{}: '{}' (reference {:08X}, base {}) in {}", number, name, ref->GetFormID(), FormLabel(base), place);
			logger::warn("  head part shape '{}': {}; the morph was skipped and the head unlocked (the face may miss some expressions)", part, sizes);
			std::string from;
			if (const auto headPart = npc ? FindHeadPart(npc, part, from) : nullptr) {
				const auto& morphs = headPart->morphs;
				logger::warn("  head part {} ({}, found in {}): from {}, last edited by {} (plugins: {})", FormLabel(headPart), PartType(headPart),
					from, FileName(headPart, 0), FileName(headPart, -1), FileChain(headPart));
				logger::warn("  mesh 'meshes\\{}'; tri files: race morph '{}', morph '{}', chargen '{}'", Text(headPart->model.c_str()),
					Text(morphs[RE::BGSHeadPart::MorphIndices::kRaceMorph].model.c_str()), Text(morphs[RE::BGSHeadPart::MorphIndices::kDefaultMorph].model.c_str()),
					Text(morphs[RE::BGSHeadPart::MorphIndices::kChargenMorph].model.c_str()));
			} else {
				logger::warn("  head part: none named '{}' among the NPC's, its face template's or its race's head parts (a part added at run time, e.g. by RaceMenu or a hair mod)", part);
			}
			if (npc) {
				logger::warn("  NPC record {}: from {}, last edited by {} (plugins: {})", FormLabel(npc), FileName(npc, 0), FileName(npc, -1), FileChain(npc));
				const auto root = npc->GetRootFaceNPC();
				const auto file = root ? root->GetFile(0) : nullptr;
				if (file && ref->GetFormID() != 0x14) {
					const auto local = file->IsLight() ? root->GetFormID() & 0xFFF : root->GetFormID() & 0xFFFFFF;
					logger::warn("  FaceGen head (when the NPC uses one): meshes\\actors\\character\\facegendata\\facegeom\\{}\\{:08X}.nif", file->GetFilename(), local);
				}
			}
			logger::warn("  reference placed by {}", FileChain(ref));

			{
				std::scoped_lock lock(g_lock);
				g_seen[a_event.key].label = std::format("'{}' ({:08X}), head part '{}'", name, ref->GetFormID(), part);
			}

			auto& shown = g_notices[ref->GetFormID()];
			if (g_settings.notify && g_showHUDMessage && shown < g_settings.notifyPerNpc) {
				++shown;
				const auto text = std::format("FaceMorphLock Fix: {}'s face data doesn't match the head ({}). See the log.", name,
					where.empty() ? "unknown place"s : where);
				g_showHUDMessage(text.c_str(), nullptr, false);
			}
		}

		void ReadIni()
		{
			constexpr auto path = "Data/SKSE/Plugins/FaceMorphLockFix.ini";
			std::ifstream  in(path);
			const bool     found = static_cast<bool>(in);
			if (found) {
				g_settings = ReadSettings(in);
			}
			logger::info("notice: bNotify={} iNotifyPerNpc={} ({}); the log line is always written", g_settings.notify, g_settings.notifyPerNpc,
				found ? "FaceMorphLockFix.ini"sv : "no FaceMorphLockFix.ini (optional, not in the download; see the README), defaults"sv);
		}
	}

	void Init(std::uint32_t a_vertexCountOffset, const std::array<std::uintptr_t, 3>& a_functions)
	{
		g_vertexCountOffset = a_vertexCountOffset;
		g_showHUDMessage = reinterpret_cast<ShowHUDMessage_t>(a_functions[0]);
		g_getDisplayFullName = reinterpret_cast<GetDisplayFullName_t>(a_functions[1]);
		g_getCurrentLocation = reinterpret_cast<GetCurrentLocation_t>(a_functions[2]);
		ReadIni();
		if (!g_showHUDMessage) {
			logger::info("notice: the game's notification function was not found; the log still names the NPC");
		}
	}

	void Record(RE::NiAVObject* a_shape, std::uint32_t a_morphVertices) noexcept
	{
		try {
			Raw raw;
			if (!a_shape || !ReadRaw(a_shape, raw)) {
				return;
			}
			const auto key = KeyOf(raw.formID, raw.part);
			{
				std::scoped_lock lock(g_lock);
				const auto       it = g_seen.find(key);
				if (it != g_seen.end()) {
					++it->second.count;
					return;
				}
				if (g_seen.size() >= kMaxReported) {
					++g_unlisted;
					return;
				}
				g_seen[key].count = 1;
			}
			const auto tasks = SKSE::GetTaskInterface();
			if (!tasks) {
				return;
			}
			auto event = std::make_shared<Event>();
			event->ref.reset(raw.ref);  // one reference, so the actor outlives the wait for the main thread
			event->raw = raw;
			event->morphVertices = a_morphVertices;
			event->key = key;
			tasks->AddTask([event]() {
				try {
					Report(*event);
				} catch (...) {
				}
			});
		} catch (...) {
		}
	}

	void LogCounts()
	{
		std::scoped_lock lock(g_lock);
		for (auto& [key, seen] : g_seen) {
			if (seen.count != seen.logged && !seen.label.empty()) {
				logger::info("  {} time(s): {}", seen.count, seen.label);
				seen.logged = seen.count;
			}
		}
		if (g_unlisted != g_unlistedLogged) {
			logger::info("  {} time(s) for more NPCs and head parts than the {} the log lists", g_unlisted, kMaxReported);
			g_unlistedLogged = g_unlisted;
		}
	}
}
