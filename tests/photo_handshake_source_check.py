"""Round 2 of the Photo Mode camera handshake: src/mod_view.c's tick, read as text (it is Windows-only and is not built
by the unit tests). The order and the calls the round-2 fixes depend on:
  1. the flag is polled before the per-tick paths (fov_lock_tick, lock_note) and re-applied after start(), whose
     tfp_wire_init clears it, before the first tfp_wire_frame;
  2. F10 is told the keys are off before the panel's tick;
  3. the toggle and editor edges are held (not told "up") while Photo Mode has the camera;
  6. fov_lock_tick, lock_note, arms_tick and private_arms_tick go through src/photo_yield.h."""
import re
import sys
from pathlib import Path

src = (Path(__file__).resolve().parent.parent / "src" / "mod_view.c").read_text()
failed = 0
checks = 0


def check(ok, what):
    global failed, checks
    checks += 1
    if not ok:
        failed += 1
        print("FAILED:", what)


def body(name):
    m = re.search(r"\nstatic [a-z ]+\b" + name + r"\([^)]*\) \{", src)
    if not m:
        return ""
    depth, i = 0, m.end() - 1
    while i < len(src):
        depth += src[i] == "{"
        depth -= src[i] == "}"
        if depth == 0:
            return src[m.start():i + 1]
        i += 1
    return ""


tick = body("tick_body")
check(tick, "tick_body found")


def at(text, needle):
    return text.find(needle)


poll = at(tick, "photo_camera_tick()")
check(poll >= 0 and poll < at(tick, "fov_lock_tick()"), "1: the flag polled before fov_lock_tick and lock_note")
start = at(tick, "start();")
reapply = tick.find("tfp_wire_set_photo_camera(&wire, photo)", start)
frame = at(tick, "tfp_wire_frame(&wire, extra)")
check(start >= 0 and reapply > start and reapply < frame, "1: the flag re-applied after start() and before the first tfp_wire_frame")
keys_off = at(tick, "tfp_mod_panel_set_keys_off(")
check(keys_off >= 0 and keys_off < at(tick, "tfp_mod_panel_tick("), "2: F10 told the keys are off before the panel's tick")
check("look_captured()" in tick[keys_off:keys_off + 120], "2: F10 off under look capture as well")
check("tfp_wire_menu_key_hold(&editor_edge" in tick, "3: the editor key's edge held while Photo Mode has the camera")
check("tfp_wire_menu_key_hold(&toggle_edge" in src, "3: the toggle key's edge held while Photo Mode has the camera")
check("key held across its end is no press either" not in src, "3: the old comment about held keys is gone")
check("tfp_photo_yield_fov_view(" in body("fov_lock_tick"), "6: fov_lock_tick yields")
lock = body("lock_note")
check("tfp_photo_yield_camera_lock(" in lock and "tfp_photo_yield_note_due(" in lock, "6: lock_note yields on the flag's edge")
arms = body("arms_tick")
head = arms[:arms.find("const bool hooked")]
after_fp = head.split("tfp_photo_yield_first_person(", 1)[-1].split("\n", 1)[-1]
check("tfp_photo_yield_first_person(" in arms and "wire.controller.enabled" not in after_fp,
      "6: arms_tick's wanted/ik/crouch/swap follow the yielded first person")
check("tfp_photo_yield_first_person(" in body("private_arms_tick"), "6: the private arms yield")
print(f"photo handshake source: {checks} checks, {failed} failed")
sys.exit(1 if failed else 0)
