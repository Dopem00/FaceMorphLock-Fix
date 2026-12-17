# Changelog

## Unreleased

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
