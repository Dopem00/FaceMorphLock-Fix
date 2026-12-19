# FaceMorphLock Fix

![FaceMorphLock Fix](docs/banner.png)

A small SKSE plugin for Skyrim Special Edition (Anniversary Edition 1.6.x / 1.7.x, and SE 1.5.97) and Skyrim VR 1.4.15,
one DLL for all of them. It fixes a game bug that
can freeze the game for good: the screen stops, the sound may loop, and nothing responds, but the game does not crash.

**Download:** [Nexus Mods](https://www.nexusmods.com/skyrimspecialedition/mods/203632) ·
[GitHub releases](https://github.com/Dopem00/FaceMorphLock-Fix/releases)

## The bug in plain words

When an NPC talks or shows an expression, the game bends the vertices of their head meshes using morphs from a `.tri`
file. Before it bends a mesh, it locks that mesh so no other thread can touch it at the same time. It then checks
whether the morph has more vertices than the mesh. If it does (a `.tri` that does not match its head mesh, which is
common with custom heads, hair, brows and other head parts), the game skips the morph, as it should. But on that path
it **forgets to unlock the mesh**.

The thread that forgot can still enter its own lock again, so nothing happens at first. The next time another worker
thread morphs that face, it waits for the lock forever. The game's job manager waits for that worker, and the main
thread waits for the job manager. The game is frozen. It tends to happen again and again at the same place, whenever the
NPC with the mismatched head part is nearby and talking or emoting.

This plugin adds the missing unlock. The morph is still skipped, exactly as the game intends, and the mesh is unlocked.

## Technical write-up

Address Library IDs are AE IDs (shared by 1.6.x and 1.7.x). The SE 1.5.97 IDs and the VR 1.4.15 offsets are in the
table under "Runtime coverage".

| ID | What it is |
|---|---|
| 26917 | Applies one face morph to a head part `BSDynamicTriShape` (called from the face-morph job: 26999 -> 26988 -> 26990 -> 26926 -> 26917) |
| 70950 | `BSDynamicTriShape` lock dynamic data (takes the shape's spin lock at +0x168, returns the vertex buffer) |
| 70952 | `BSDynamicTriShape` unlock dynamic data (releases that lock) |
| 35409 | Main thread: wait for the JobListManager to finish its job lists |

Inside 26917 (offsets from the 1.7.104 build):

```
+0x57  mov rdi,rax                    ; rdi = the BSDynamicTriShape
+0x5A  mov [rsp+0xA8],rax
+0x62  mov rcx,rax
+0x65  call 70950                     ; lock
...
+0x73  mov ebx,[r14+0x30]             ; morph vertex count
+0x77  movzx ecx,word [rdi+0x15A]     ; shape vertex count
+0x7E  cmp ecx,ebx
+0x80  jb +0x4A5                      ; morph bigger than shape -> epilogue, NO unlock   <-- the bug
...
+0x472 mov rcx,[rsp+0xA8]
+0x47A call 70952                     ; unlock (normal path only)
...
+0x4A5 mov rbx,[rsp+0xA0]             ; epilogue
```

The spin lock lets its owner re-enter, and it counts the entries. Each skipped morph leaves one more count held by
whichever job thread ran it. When a different job thread later morphs the same shape, it spins in `BSSpinLock::Lock`
(sleeping 1 ms per round) forever.

### How to recognise it in a crash or hang log

The game is frozen but has not crashed. If you take a dump of the hung process (BlackBox, a crash logger with hang
detection, or Task Manager -> Create dump file and a debugger), you see:

- the **main thread** inside `Main::Update` (AE ID 36564), waiting in **ID 35409** (`WaitForSingleObjectEx`, infinite)
  for the JobListManager. Hook DLLs on the main thread's stack (anything that detours `Main::Update`) are only
  bystanders;
- the **JobListManager** thread waiting (infinite) for one of its job lists (ID 35423);
- one **job worker thread** in the face-morph job (`26999 -> ... -> 26917 -> 70950`), spinning in `BSSpinLock::Lock`
  (ID 13663) with `Sleep(1)`. Hang detectors often call this "no busy thread" because it sleeps;
- the lock at `+0x168` of a `BSDynamicTriShape` whose parent is a `BSFaceGenNiNode`, owned by another (idle) job worker,
  with a count of 1 or more.

## The fix

The plugin points that one `jb` at `+0x80` to a small piece of code in the SKSE trampoline:

```
lock inc qword [counter]   ; how many times the leak path was taken (for the log)
mov rcx, rdi               ; the shape that was locked at +0x65
call 70952                 ; unlock it
jmp 26917+0x4A5            ; the same epilogue as before
```

Only `rax` and `rcx` are changed, and the epilogue needs neither. The stack is 16-byte aligned at that point, so the call
follows the Windows x64 ABI. Nothing else in the game is changed.

### On SE 1.5.97 (from 1.1.1)

A player sent us the code of SE ID 26342 (thank you, Enzio991102). It is the same function at the same offsets (lock at
`+0x57`, unlock at `+0x472`, epilogue at `+0x4A5`, the same frame) except the check, which SE compiles as a bool:

```
+0x7E  cmp ecx,ebx
+0x80  setae cl                       ; cl = shape >= morph
+0x83  test cl,cl
+0x85  jz +0x4A5                      ; morph bigger than shape -> epilogue, NO unlock   <-- the same bug
+0x8B  mov ebp,[r14+0x2C]             ; first instruction after the check; rdi is first changed at +0x8F
```

On SE the plugin points that `jz` at `+0x85` to the same cave. At the `jz`, `rdi` still holds the shape, the stack is the
same as at AE's `jb`, and nothing after it reads the flags or `cl`. The objects the game destroys before the epilogue
(`[rsp+0x38]` at `+0x49B`, `[rsp+0x28]` at `+0x490`) are built after `+0x8B`, so the game skips those destructors on this
path too, as before. 1.1.0 looked for AE's `jb` on SE and logged `not applied (bytes differ)` there.

### Safety

Before writing anything, the plugin checks:

- the lock block (`+0x57`) and that its call goes to ID 70950;
- the vertex check (`+0x6A` ... `+0x81`) and that the `jb` goes to `+0x4A5` (SE: `+0x6A` ... `+0x86`, with
  `setae cl / test cl,cl` and the `jz` at `+0x85`);
- the normal unlock block (`+0x472`) and that its call goes to ID 70952;
- the epilogue bytes at `+0x4A5`.

If any check fails, it logs `not applied (bytes differ)` and patches nothing. If the `jb` already points outside the
function (another plugin patched the same spot), it logs that and patches nothing. The final write is checked against
the bytes it read just before.

### Runtime coverage

| Runtime | Status |
|---|---|
| 1.7.104 | Verified: the bytes were checked against the game's code, and the fix was tested in game (a freeze that happened 3 times in 3 tries did not happen in 4 tries) |
| Other AE builds (1.6.x, other 1.7.x) | Byte-check guarded: patched only if every byte matches, otherwise "not applied" |
| SE 1.5.97 | From 1.1.1: the pattern is the code a player's 1.5.97 log showed us (the check as `setae` + `jz`). Patched only on an exact match. Tested in game by a player: 1.1.1 logged `applied: ID 26342 +0x85` (byte-for-byte match) and the game ran fine (thanks, Enzio991102) |
| VR 1.4.15 | From 1.1.1 it loads (1.1.0 stopped the game on load, see "On VR 1.4.15" below). Tested in game by a player: 1.1.1 logged `applied: offset 0x3E5D80 +0x85` and the code matched the expected pattern byte for byte (thanks, ITSCOMING). Patched only if the code matches the AE or the SE shape of the check byte for byte, with the vertex count read at `[rdi+0x19A]` (VR's BSTriShape data sits 0x40 later); otherwise it logs "not applied" plus the function's bytes |

SE IDs (from 1.1.0) and VR offsets (from 1.1.1):

| | AE | SE 1.5.97 | VR 1.4.15 (fixed offset, no ID) |
|---|---|---|---|
| face morph function | 26917 | 26342 (`0x1403D6410`) | `+0x3E5D80` (`0x1403E5D80`) |
| lock dynamic data | 70950 | 69566 (`0x140C723C0`) | `+0xCB8770` (`0x140CB8770`) |
| unlock dynamic data | 70952 | 69568 (`0x140C72420`) | `+0xCB87D0` (`0x140CB87D0`) |

Sources: meh321's SE-to-AE address match (`se-ae-attempted-match.csv` in
[alandtse/skyrim_vr_address_library](https://github.com/alandtse/skyrim_vr_address_library)) maps SE `0x1403D6410` to
AE 1.6.318 `0x1403EE300` (ID 26917) and the two lock functions to 70950 / 70952. The SE and VR functions are `0x4D0`
bytes long, like AE's. The VR addresses come from the same repo's `addrlib.csv`, the source of the VR Address Library.
The SE and VR code bytes have not been seen by us. That is why the plugin checks the full pattern first and, on a
mismatch, writes the whole function to its log. (From 1.1.1: the SE and VR bytes have now been seen in players' logs, and both matched.)

### On VR 1.4.15 (from 1.1.1)

1.1.0 did not load on VR. SKSEVR showed `REL\IDDB.cpp(31): Failed to find the id within
the address library; 26342` and the game stopped (thank you to ITSCOMING, who reported it). The reason: SE ID 26342
is in the VR Address Library's match list (`addrlib.csv`, row `0x1403e5d80,0x1403d6410,26342`) but not in the curated
database the VR Address Library mod ships (`database.csv`). The two lock functions are in both.

From 1.1.1 the plugin does not look anything up on VR. It uses the three functions' offsets in `SkyrimVR.exe` 1.4.15
directly: `+0x3E5D80` (face morph), `+0xCB8770` (lock), `+0xCB87D0` (unlock), from the `addrlib.csv` rows for SE
26342 / 69566 / 69568 in [alandtse/skyrim_vr_address_library](https://github.com/alandtse/skyrim_vr_address_library).
VR has only one build, so fixed offsets cannot go stale, and on VR the plugin has no ID that could be missing. On another VR version it
logs `not applied` and does nothing. The byte check is the same as everywhere: the lock call must go to `+0xCB8770`, the
normal unlock call to `+0xCB87D0`, and the check must jump to the function's own epilogue, or nothing is written and
the function's bytes go to the log. Tested in game on VR 1.4.15 by ITSCOMING (19 Dec 2026): `applied: offset 0x3E5D80 +0x85`, the pattern matched byte for byte.

On every runtime, the plugin now looks its Address Library IDs up in the loaded table before it uses them. An ID that
is missing, or a missing Address Library file, is one `not applied` line in the log, never a load error.

If you play on SE or VR, please send us your `FaceMorphLockFix.log` (GitHub issue or Nexus comment), whether it says
`applied` or `not applied`.

## Log

`Documents/My Games/Skyrim Special Edition/SKSE/FaceMorphLockFix.log`

- `applied: ID 26917 +0x80 ... cave at 0x...`: the fix is active.
- `not applied (bytes differ): ...`: your game's code is different. Nothing was changed. The lines after it, from
  `code dump for the author` to `code dump end`, are the function's bytes: please send them to us.
- `SE runtime: ...` / `VR runtime: ...` and `... the code matched the expected pattern byte for byte`: you are on a
  runtime we could not test yet, and the fix applied. Please tell us. On SE 1.5.97, 1.1.1 should log
  `applied: ID 26342 +0x85 ...` and `... byte for byte (setae+jz at +0x85) ...`.
- `not applied: Address Library ID N is not in this game's address library, nothing patched`: your Address Library
  file does not have one of the IDs. Nothing was changed and the game runs as without the plugin. Please tell us your
  game version.
- VR: `FaceMorphLockFix.log` is in `Documents/My Games/Skyrim VR/SKSE/`. 1.1.1 should log
  `VR runtime: the offsets and code bytes ...`, then either `applied: offset 0x3E5D80 +0x80 ...` (or `+0x85`) and
  `VR 1.4.15.0: the code matched ...`, or `not applied (bytes differ)` with the code dump. Both are worth sending.
- `not applied: ... another plugin has patched this spot`: another fix is already there. Nothing was changed.
- `leak path taken N time(s) since the game started`: written on new game, load and save. Each time is one place where
  the game would have left a face locked. A number above 0 means a head part's `.tri` does not match its mesh. The plugin
  handles it, but that NPC may miss some expressions (that part is not changed).

## Install

Requirements: [SKSE64](https://skse.silverlock.org/) and [Address Library for SKSE Plugins](https://www.nexusmods.com/skyrimspecialedition/mods/32444)
(AE version on AE, "All in one" on SE 1.5.97). On VR: [SKSEVR](https://skse.silverlock.org/). From 1.1.1 the
plugin does not read the [VR Address Library for SKSEVR](https://www.nexusmods.com/skyrimspecialedition/mods/58101)
(most VR setups have it for other plugins; it does no harm).

Get it from [Nexus Mods](https://www.nexusmods.com/skyrimspecialedition/mods/203632) or the
[GitHub releases](https://github.com/Dopem00/FaceMorphLock-Fix/releases). Install with your mod manager, or copy `SKSE/Plugins/FaceMorphLockFix.dll` into `Data/SKSE/Plugins/`. It has no
`.esp` and no settings. It is safe to add or remove at any time, because it writes nothing into saves.

## Building from source

Needs: Visual Studio 2022 (C++ desktop workload or Build Tools), CMake 3.24+, Ninja, vcpkg, and a checkout of
[alandtse/CommonLibVR](https://github.com/alandtse/CommonLibVR) (branch `ng`, 12.1 or newer).

```bat
set VCPKG_ROOT=C:\path\to\vcpkg
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake ^
  -DVCPKG_TARGET_TRIPLET=x64-windows-static ^
  -DCOMMONLIB_PATH=C:\path\to\CommonLibVR
cmake --build build --config Release
```

Run it from a "x64 Native Tools Command Prompt for VS 2022". The DLL and PDB end up in `build/`.

## Credits and licence

- Fix and plugin: Dopem. GNU GPL v3 or later, see `LICENSE` and `NOTICE`. You may use, change and redistribute it,
  and build on it, as long as what you share stays under the GPL with its source available, and you keep the credit
  "FaceMorphLock Fix by Dopem" with a link to https://github.com/Dopem00/FaceMorphLock-Fix (an additional term under
  GPL v3 section 7(b), written in `NOTICE`).
- Built on [CommonLibSSE NG](https://github.com/alandtse/CommonLibSSE-NG) (GPL-3.0-or-later with the Modding and
  Linking Exceptions), [spdlog](https://github.com/gabime/spdlog) and [{fmt}](https://github.com/fmtlib/fmt) (MIT),
  [Xbyak](https://github.com/herumi/xbyak) (BSD-3), DirectXMath and DirectXTK (MIT) and rapidcsv (BSD-3); their
  licence texts are in `THIRD-PARTY-NOTICES.txt`.
- [Address Library for SKSE Plugins](https://www.nexusmods.com/skyrimspecialedition/mods/32444) by meh321.
- Found with a hang dump read by hand. Thanks to everyone who wrote hang and crash loggers.

## Thanks

- ITSCOMING: reported the VR load error and tested 1.1.1 on Skyrim VR 1.4.15 (applied).
- Enzio991102: posted the SE 1.5.97 code dump the SE pattern is built from, and tested 1.1.1 on SE 1.5.97 (applied).
