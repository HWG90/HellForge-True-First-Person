# The arms in the player's shadow

Written 2026-12-07 (branch `feat/arm-shadows`, from main at e1f1086).

## What was asked

The user (2026-12-07): "can we redraw the shadows for the arms on the player mesh. Its missing in the player shadow". In
first person, the player's shadow on the ground and on walls has no arms.

## Why the shadow has no arms

The avatar is dressed in pieces: three layers (armour, undergarment, accessory) of ten slots, each slot a unit hung on
the body node to node (`docs/design/specs/2026-11-29-armor-shoulders.md`). Slots 6 and 7 are the left and the right arm:
sleeves, gloves, gauntlets.

1. **The game moves the arm pieces to the first-person rig.** In the native first-person view (camera kind 6) the game
   unhangs both arm slots of every layer from the third-person body and hangs them on the first-person rig, which stands
   at the camera. The slots dump of round 80 (`FPV head visibility: slots (kind 6)`, many sessions in `~/.cache/tfp-r8*`):
   `layer 0 slot 6 (left arm) ... on the rig, 5 meshes: 253 253 253 253 253`, the same for slot 7 and for layer 1, while
   the hips, the legs, the torso, the shoulders and the helmet stay `on the body`.
2. **Head visibility switches their shadow off there.** Retail's model shadow source (`src/model_shadow_source.c`) lists
   the rig, the pieces hung on it and the weapon tree, and head visibility gives each of those rows `SHADOW_ONLY`: the
   `shadow_caster` pass off (mask 253 above: bit 2 clear). Without that the rig's arms would cast a shadow at the camera:
   floating arms in front of the head, holding the gun at the eye.
3. **The body keeps its shadow, without arms.** The body's own shadow pass is forced on (`body_only` row) and the hidden
   head, torso and shoulders keep their shadows (`PASSES`: camera off, shadow on). Nothing of the arms is left on the body.

So nothing casts the arms where the body's arms are. The head and the helmet keep theirs because they never leave the body.
The body's arm joints are still animated by the game in first person (the probe of 2026-11-20: idle, walk, aim, reload,
swap, all on the body's arm joints; the first-person rig barely moves), so the right shadow is the body's arms.

## The fix

`src/arm_shadow.h` (pure), `src/arm_drive.c` (`tfp_arm_drive_shadow_scene`, `_map`, `_copy`: reads), `src/mod_view.c`
(`arm_shadow_tick`, the game thread, through the engine's Lua).

- **A shadow-only copy of each arm piece that is off the body.** For each arm piece of the local avatar (slots 6 and 7 of
  every layer, at most six), when the piece is not hung on the body the tick spawns a unit of the piece's own resource
  in the main world (`World.spawn_unit`), switches every mesh's camera pass and shadow pass off
  (`Unit.set_mesh_visibility ... "default"` / `"shadow_caster"`, read back from each mesh's pass byte `+0xDC`), and hangs
  it on the body. The resource is the one `Unit.debug_name` names (`#ID[16 hex]`): unit `+0x358` is 0 for armour pieces,
  and spawning from it gave a one-mesh unit whose links to node indices it did not have crashed the game
  (`helldivers2.exe+0x669d8a`, candidate 1). So the copy must be the piece's twin (the same node count and node names,
  `tfp_arm_drive_shadow_twin`) before anything is linked; otherwise it is destroyed.
- **Hung where the game hangs the piece in third person.** Each node the game has linked to the piece's mount (link word
  mode 2, the mount's node in the high half) is linked to the body's node of the same name (`World.link_unit`), its local
  pose the identity (`Unit.set_local_pose`, `Matrix4x4.identity()`); the mount's root, which the body does not name, goes to
  the body's root. Nodes the game left to the piece's own graph stay so. The body's animation then poses the copy every
  frame, with no work per frame here: the shadow's arms are the body's arms (hip, aim, reload, swap, throw), not the
  first-person arms at the camera. A copy whose links could not all be made is destroyed at once, never shown.
- **Cast only in place of the piece** (`tfp_arm_shadow_shown`): the view on, the body casting (a seat takes the body's
  shadow, round 38), the piece alive, off the body and casting nothing. So no shadow is doubled: in third person the piece
  is on the body with its own shadow; in the head camera's stretch of a swap or a throw, where head visibility holds no model
  shadow rows, the rig's arms cast their own (as before) and the copies are hidden. Only the `shadow_caster` pass of each
  mesh is switched to show or hide a copy. `Unit.set_unit_visibility(true)` turns every pass of every mesh back on, the
  camera's too: with it (candidate 2) grey copy arms covered the first-person gauntlet. The camera pass is read back every
  tick and switched off again if anything turned it on (counted in the log line, 0 in every session).
- **Lifetime** (`tfp_arm_shadow_step`): spawned when needed, kept while the view is on and the slot holds the same piece on
  the same body in the same world, destroyed when the view goes off (U), the piece changes (an armour change) or goes,
  forgotten when its world goes (a new mission). A failed spawn is tried again a second later.
- **Every arm mode.** Animated arms on or off, the regular rig, the private arms prototype: all of them draw the arms from
  the game's arm pieces on the first-person rig (or from the private unit, whose shadow is off), and none of them changes
  where the body's arms are. The copy is the body's, so it is the same in every mode.
- **Head and helmet.** Untouched: head visibility owns their passes as before.
- **Off for comparisons:** `arm_shadow.txt` beside `locked_view.json`, text starting with `off` (a test file, read once a
  second).

The log: `Arm shadows: piece ... copy N spawned, M meshes shadow only, K of K mounted nodes hung on the body ...` once per
copy, `Arm shadows: copy N of piece ... casts|hidden (kind ...)` at each change, and once a second while copies exist
`Arm shadows: C copies, S casting; readback at most X m from the body's nodes; ...` (the readback compares each linked node's
world position with its body node's; 0 when the copy follows the body exactly).

## Tests

`tests/arm_shadow_test.c` (`tests/run-arm-shadow.sh`): the node map by the mount's names (the later of two body names, the
roots, own children and roots left alone, unnamed and out-of-range mounts counted missing, nothing linked), the shadow bit,
the cast rule (every fact on its own hides the copy), the slot's step (spawn, keep, destroy on view off, piece gone or
changed, forget with its world) and the readback's gap. Written first; it failed to build without `src/arm_shadow.h`.

## In the game

The harness, build 25480438, HellForge 0.5, candidate DLL `1876161e251758ec3d724479aa57736eacff96c34e9f59d5b9e1a788a5bec8db`.
Evidence in the round's stage folder (`work/tests/arm-shadows.5aCnL9`, not tracked).

- **Before (RC79, e1f1086's DLL `60ce346d…`)**: `rc79/` shots looking down at the shadow at hip, aim and reload: head, torso
  and cape, no arms.
- **After, Riggs' Room** (`cand3/pairs/sheet-pairs.png`, the lever off and on in the same pose): an arm reaches forward in
  the shadow at hip, shoulder aim and reload. The first-person view is the same with the lever off and on (mean difference
  of the arm and gun region 2.4 to 3.4 of 255, the idle sway; `cand3/pairs/diff.txt`). Log: 4 copies (two layers dressed),
  readback 0.000000 m, 0 taken out of the camera's pass again, 0 errors.
- **Swap**: in the head camera's stretch the game's own rig arms cast at the camera before and after (as RC79); the copies
  are hidden there, so no shadow is doubled.
- **Mission** (difficulty 1, `cand3/mission/sheet-mission.png`): copies spawned and cast with 0 errors; a new world gave new
  copies. The shadow is faint at dusk in the foliage, so the shots show little of it.
- **Animated arms on** (`cand3/mission-animated/sheet.png`, the `shake_try.txt` lever `arms=on`, removed afterwards): 4
  copies casting, readback 0 m, 0 errors; the first-person view unchanged.
- **Candidate 1** crashed on linking (the resource above); **candidate 2** showed the copies in the camera pass (the
  visibility call above). Both are fixed in the committed code.

## Open

- The mission shadow is not clearly visible in the captures (dusk light); the log says the copies cast.
- A sleeve the game leaves on the body (a redress) is not copied, as it casts already; untested.
- Copies stay in the world if the DLL unloads without the view switched off first (U); the next world change drops them.
