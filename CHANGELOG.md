# Changelog

## Unreleased

- Licence is now the Apache License 2.0 with a NOTICE file (1.0.0 was released under MIT): use, change and
  redistribute it freely, but keep the NOTICE file with it and credit "FaceMorphLock Fix by Dopem".
- README banner image.

## 1.0.0

- First release.
- Fixes the lock leak in Skyrim's face-morph function (Address Library ID 26917, AE). When a face morph has more
  vertices than the head mesh, the game skips the morph but never unlocks the mesh. That can freeze the game for good.
  The early exit now unlocks the mesh first.
- Patches only when every expected byte matches. Otherwise it logs "not applied" and changes nothing.
- Logs to `FaceMorphLockFix.log` and counts how often the leak path was taken (written on new game, load and save).
- Supports AE (1.6.x / 1.7.x) only. Tested on 1.7.104. On SE 1.5.97 and VR it logs "not applied" and does nothing.
