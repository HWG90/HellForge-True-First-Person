# A safe start after a crash at start (round 57)

Two testers reported an access violation (0xC0000005) at the game's start, only with True First Person. The
round-56 diagnosis (`~/.cache/tfp-round56/diagnosis.md`) found no cause it could prove, and ranked three
places in the mod that could fault on another machine. Round 57 makes all three defensive.

## 1. Start-up breadcrumbs and a safe start (`src/start_trace.c`)

Before each risky step of the start, the mod appends one line `begin <step>` to `start-progress.txt` in its own
user folder (`%LOCALAPPDATA%\Goose\HellForge\TrueFirstPerson`, where `settings.json` is saved; HellForge
redirects it under `Documents\HellForge\userdata\environment\Local`, never the game folder) and flushes it
(`FlushFileBuffers`). The mod log gets the same line (`Start: <step>`). After the step, `done <step>` is
written without a flush: a process that faults keeps what it wrote; only a machine that stops loses it. When the
start-up is complete (the quit guard tried, the engine checks run, the editor and menu settled; at most
30 seconds after `Ready.`), the file is rewritten, flushed, to its header (the DLL's size and time), what is left
of the record and `end complete` (`end over` for a refused start or a session that ended first). It is never
deleted: HellForge's sandbox runs the game on a copy of `userdata\environment` and copies back files only, never a
deletion (Fork/HellForge `src/HellForge.Core/SandboxFolders.cs`, `PlaySession.CleanUp.cs`,
`NativeSandboxCopyBack.cs`), so a removed file comes back as it was before the removal and its record stays for good.
A file whose last line is an `end` line skips nothing.

When the folder takes no file, the record is off for that session: round 58's sandbox check (`src/sandbox_env.h`)
runs at init, before the record is opened, and when its probe file is refused the mod keeps the record in memory
only; the same happens when the first rewrite fails. One line says `Start: the start-up record is off for this
session (...)`, the steps are said in the log only, and nothing is skipped, whatever an older file says (a record
that cannot move on would hold a stale skip for good). A write that fails later in a start leaves that start
untraced and marks the file `end untraced` when it still takes that, so a begin whose done never reached the disk
skips nothing.

The steps, in the order they run, and what a start that skips one goes without:

| Step | Where | Skipping it loses |
|---|---|---|
| `lua51-hooks` | init, `tfp_win_engine_init` | the engine bridge: head and body hiding, sleeves, hand grips, the engine's aim button |
| `first-tick` | the first tick, up to the image checks | nothing: the first tick's checks wait 15 s after the game's first update |
| `image` | `tfp_win_setup`, the conflicting mod, `image_is` | everything for that start (the mod refuses) |
| `pins` | the code pins and the entity fields | everything for that start (the mod refuses) |
| `lua51-check` | lua51.dll's size and time, the hooks armed, the state caught | the engine bridge (the hooks stay passive) |
| `settings` | `start()`: settings, binders, `on_enable` | everything for that start (the mod refuses) |
| `engine-head` | head visibility's engine-function check | head and body hiding |
| `engine-arms` | the arm pieces' check | sleeves |
| `engine-grip` | the grip hand's check | hand grips |
| `maths` | the engine maths check | sleeves and hand grips |
| `editor-panel` | the placement editor's NEST panel | the placement editor (Page Up) |
| `quit-guard` | the hook on `game.dll+0x873a70` | the quit guard (the game may fault while closing, as without the mod) |
| `menu` | the settings registered with DBF-MCM | the DBF-MCM page: the settings are in the mod's own NEST panel |
| `settings-panel` | the mod's own NEST settings panel | the in-game settings panel (F10 opens nothing) |

At the next start, a file whose last line is `begin X` means the game closed inside X: the mod logs
`Start: the last start stopped at X`, skips only X for that start, and says so once in the log and once on the
screen (a NEST HUD notice, unless the skipped step is a NEST registration). A last line `done X` or `skip X`
means the game closed between steps: nothing is skipped. A refused start, or a session that ended before the
start-up was complete, is no stop.

One stop is forgiven: the start after the skipping one tries X again (a one-off crash such as HellForge
0.5.0-beta's loader race costs nothing for good). A second stop at X, with no start in between that ran X to its
end, holds X: it is skipped at every start until a start that runs it reaches the end of start-up. Since a held
step is never run, that needs a new copy of the mod (the file names the DLL's size and time) or the file deleted.

Only the first begin and the first done of a step are written. A step retried later (the pins every 500 ms while
the code pages are unreadable) is unmarked after its first try; a crash then shows `done <step>` last and skips
nothing.

## 2. lua51.dll's hooks are passive until verified (`src/engine.c`)

The hooks on `lua_pcall` / `lua_close` are still placed at init (so that True First Person stays the first link
of the chain, ahead of Photo Mode and DBF, as every session so far ran it), but until the first tick has passed
`image_is`, the pins and a check of lua51.dll (`eng_arm`: the module by that name is the one hooked at init, and
its PE time stamp and image size are build 25480438's, 0x56587fff and 0x73000), both hooks pass straight through
with no Lua API call at all.

Armed, they act only on the game thread (the tick's): a call on any other thread passes through untouched. On the
game thread, before the game's state is known, a state is looked at once (stack-neutral reads of
`stingray.Unit.set_mesh_visibility`); a state that is not the game's is remembered (eight of them) and not looked
at again for 2 seconds (so that the game's own state, met before its `stingray` table is set up, is not lost). Once the game's state is caught, every other state passes through untouched, and the close
hook lets the game's state go by its pointer alone on any thread.

Arming later still catches the state: the game runs a script call on its thread every frame, and the tick waits
(at most 3 seconds) for the catch before `start()`, so the Ready lines come in the same order as before.
`tests/engine_passive_test.c` proves each of these against a fake lua51.dll that counts every API call.

## 3. The quit guard (`src/quit_guard.h`, `src/quit_guard_thunk.S`)

The check before hooking was a 20-byte MSVC prologue, which occurs 1823 times in game.dll. The pin is now the
routine's first 93 bytes, through its first two releases (rip-relative displacements included), which occur
once in game.dll of build 25480438 (both the saved image and the image as HellForge 0.5 rewrites it). It is
compared through `read_code` (the code before any hook) and the hook is refused on any difference; the live
first 20 bytes must still equal it (else another mod hooks it).

The detour is assembly: RCX, RDX, R8, R9 pushed and XMM0-XMM3 stored around the C work
(`tfp_quit_release_work`), all restored, then a jump (not a call) to the original, so the original gets the
caller's return address, shadow space and stack arguments as they were. `tools/check_quit_thunk.py` checks the
assembled code at every build; `tests/quit_guard_thunk_test.c` runs it with six integer and four floating
arguments.

## What only a live run can show

- That `start-progress.txt` is made in the redirected user folder, ends `end complete` after `Start: complete`, and
  that a sandboxed session's copy-back carries it (tests/test_harness_round57.py models the copy-back).
- That `lua51.dll checked` comes before `the engine's Lua state is …` and the Ready lines keep their order.
- That the quit guard's 93-byte pin matches the live `read_code` bytes under HellForge 0.5 (it matches both
  saved images) and `Quit guard: on` is still logged.
- Whether a tester's crash stops inside one of these steps at all.
