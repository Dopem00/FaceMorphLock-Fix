# Changelog

## 1.2.2

- Fixed: the plugin did not start when the path to your Documents folder has letters that Windows can't write in its
  own language (a Chinese user name on an English PC, for example), or when the log file could not be written.
- No change to the fix itself, its settings or its log lines. If the plugin starts for you now, you notice nothing.

## 1.2.1

- `FaceMorphLockFix.ini` is no longer in the download, so a mod manager update never overwrites your settings. Without
  it the defaults apply (notice on, one per NPC per game session), as before. To change a setting, make the file
  yourself; the README ("Which NPC") has its text and rules, and the repo keeps it as `FaceMorphLockFix.ini`.
- If you edited the 1.2.0 ini, keep your copy: move it into its own small mod (or MO2's overwrite folder) before you
  update, because updating with "Replace" removes the old mod folder and the ini in it.
- The `no FaceMorphLockFix.ini` log line now says the file is optional and not in the download. The README, LICENSE,
  NOTICE and THIRD-PARTY-NOTICES now sit in `SKSE/Plugins/FaceMorphLockFix/` in the zip (as in Dopem's other fixes),
  not at the root of `Data`. No change to the fix or the notice.
- Built with the shared C runtime (`/MD`, the Microsoft Visual C++ Redistributable) instead of building it into the
  DLL. A DLL with the C runtime built in takes fiber local storage (FLS) slots, and Windows 7 and 8 allow only 128 per
  process; when a setup runs out, the game crashes at launch. Needs the latest Visual C++ 2015-2022 Redistributable
  (x64), which most setups already have.

## 1.2.0

- New: the plugin says which NPC it stepped in for (idea: Afeiteng). Each time the fix takes the leak path for a new
  NPC and head part, `FaceMorphLockFix.log` names the NPC (display name, reference and base FormID), the cell, the
  location and position, the head part shape and its vertex counts (mesh vs morph), the head part (EditorID, type,
  mesh, `.tri` files, the plugin it comes from and the last plugin that edits it), the NPC record's plugins, its FaceGen
  head path, and the plugin that placed the reference. Once per NPC and head part per game session.
- New: an on-screen notice, `FaceMorphLock Fix: <Name>'s face data doesn't match the head (<place>). See the log.`, at
  most once per NPC per game session.
- New: `SKSE/Plugins/FaceMorphLockFix.ini` (optional): `bNotify=true` (the notice; the log is always written) and
  `iNotifyPerNpc=1`. Missing file or line = the default.
- The save / load count line is followed by the count for each NPC and head part.
- The fix is unchanged: the same jump on the same runtimes (AE `+0x80`, SE / VR `+0x85` or `+0x80`), the same byte
  check, the same unlock. The cave then calls the plugin's recorder with the shape and the morph's vertex count, which
  reads a few fields and leaves the rest to the main thread (SKSE task). The three game functions the notice uses are
  looked up without the fatal path (AE 52933 / 19781 / 19812, SE 52050 / 19354 / 19385, VR fixed offsets); a missing
  one only drops that detail.
- Tests: `tests/settings_test.cpp` (the ini reader); `tests/lookup_test.cpp` also checks the notice IDs, and on VR
  their offsets against the VR Address Library's `database.csv`.

## 1.1.1

- VR 1.4.15: the plugin loads again. 1.1.0 stopped the game on load with `Failed to find the id within the address
  library; 26342`: SE ID 26342 is in the VR Address Library's match list (`addrlib.csv`) but not in the database it
  ships (`database.csv`). On VR the plugin now uses the fixed offsets of the three functions in `SkyrimVR.exe` 1.4.15
  (`+0x3E5D80` face morph, `+0xCB8770` lock, `+0xCB87D0` unlock, the `addrlib.csv` rows for SE 26342 / 69566 / 69568)
  and reads no Address Library. Same byte check as before; still not tested in game.
- All runtimes: Address Library IDs are looked up in the loaded table before use. A missing ID or a missing Address
  Library file is one `not applied` line in the log instead of a load error.
- SE 1.5.97: the fix now applies. A player's log showed that SE compiles the vertex check as `setae cl / test cl,cl /
  jz` (jz at `+0x85`) where AE has one `jb` (`+0x80`); 1.1.0 looked only for the AE shape and logged "not applied
  (bytes differ)". The `jz` is taken in the same case (the morph has more vertices than the head mesh) and skips the
  unlock the same way, so it now goes to the same cave: unlock the shape, then the same epilogue. Everything else in the
  function matched AE at the same offsets. Patched only on an exact match, as before; not tested in game yet.
- VR 1.4.15: accepts either shape of the check (AE's `jb` or SE's `setae` + `jz`), with the vertex count at
  `[rdi+0x19A]`. Still needs a player's log.
- AE: unchanged (same check, same bytes written, same log lines).
- The byte check is in `src/Pattern.h`, with a unit test (`tests/match_test.cpp`) that runs it on the SE dump and on
  the AE 1.7.104 code.
- Builds carry no machine paths: source paths are relative (`/d1trimfile`) and the DLL names only `FaceMorphLockFix.pdb`
  (`/PDBALTPATH:%_PDB%`).

## 1.1.0

- SE 1.5.97 and VR 1.4.15 support, in the same DLL as AE. Needs a player's log to confirm: the SE and VR code was not
  available to us. IDs: SE 26342 (face morph), 69566 (lock), 69568 (unlock), from meh321's SE-to-AE address match; VR
  through the VR Address Library. The plugin patches only if the code matches the AE pattern byte for byte (on VR with
  the vertex count at `[rdi+0x19A]`).
- On any byte mismatch, the log now also holds the function's bytes ("code dump for the author"), so a player can send
  them to us. AE behaviour is unchanged.

## Unreleased (after 1.0.0)

- Licence is now the GNU GPL v3 or later (1.0.0 was first released under MIT): use, change and redistribute it;
  shared versions stay GPL with source, and keep the credit "FaceMorphLock Fix by Dopem" (NOTICE, GPL v3 section 7(b)).
- README banner image.
- THIRD-PARTY-NOTICES.txt with the licences of everything compiled into the plugin (CommonLibSSE NG is
  GPL-3.0-or-later with the Modding and Linking Exceptions, which is also why this plugin is GPL).

## 1.0.0

- First release.
- Fixes the lock leak in Skyrim's face-morph function (Address Library ID 26917, AE). When a face morph has more
  vertices than the head mesh, the game skips the morph but never unlocks the mesh. That can freeze the game for good.
  The early exit now unlocks the mesh first.
- Patches only when every expected byte matches. Otherwise it logs "not applied" and changes nothing.
- Logs to `FaceMorphLockFix.log` and counts how often the leak path was taken (written on new game, load and save).
- Supports AE (1.6.x / 1.7.x) only. Tested on 1.7.104. On SE 1.5.97 and VR it logs "not applied" and does nothing.
