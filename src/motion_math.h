/* Bob, sway and sprint-pose arithmetic. Translation of retail
 * src/first_person/motion.lua at 0.5.41-smooth.66 (commit 1d0d453);
 * tests/vectors/motion_vectors.h holds that file's own answers. Line numbers
 * in motion_math.c are the Lua file's.
 *
 * Pure: no engine, no clock, no memory. All arithmetic is in double, as Lua's;
 * nothing is converted to float here (the consumer, locomotion's to_parent,
 * takes doubles too).
 *
 * Lua values that C types cannot hold are spelled out:
 *  - a field that may be nil, a boolean or "something else" is a TfpMotionFlag;
 *  - a field that may be nil, a number or "something else" is a TfpMotionNumber;
 *  - a sample number that is not a number at all is passed as NaN (retail
 *    refuses both the same way, motion.lua:9);
 *  - the owner (a non-empty string or a finite number in retail) is a key:
 *    equal keys, equal owners; has_owner false stands for nil, '' and the rest. */
#ifndef TFP_MOTION_MATH_H
#define TFP_MOTION_MATH_H
#include <stdbool.h>
#include <stdint.h>

typedef enum TfpMotionFlag { TFP_MOTION_ABSENT, TFP_MOTION_FALSE, TFP_MOTION_TRUE, TFP_MOTION_OTHER } TfpMotionFlag;
typedef enum TfpMotionKind { TFP_MOTION_NIL, TFP_MOTION_NUMBER, TFP_MOTION_NOT_NUMBER } TfpMotionKind;
typedef struct TfpMotionNumber { TfpMotionKind kind; double value; } TfpMotionNumber;

/* The nine settings of motion.lua:41, in that order (the first invalid one names the error). */
enum { TFP_MOTION_BOB_STRENGTH, TFP_MOTION_BOB_SPEED, TFP_MOTION_SWAY_STRENGTH, TFP_MOTION_SWAY_SPEED,
       TFP_MOTION_SPRINT_STRENGTH, TFP_MOTION_CAMERA_BOB_STRENGTH, TFP_MOTION_CAMERA_BOB_SPEED,
       TFP_MOTION_CAMERA_SWAY_STRENGTH, TFP_MOTION_CAMERA_SWAY_SPEED, TFP_MOTION_SETTING_COUNT };
extern const char *const tfp_motion_setting_names[TFP_MOTION_SETTING_COUNT];

/* Beyond retail (round 60, "feels like the base game"): three more strengths, each 0 .. 2 (0 off, 1 the tuned
 * amount). Absent (nil) keeps what the model has; tfp_motion_math_init leaves all three at 0, so a model nobody gives
 * them to answers as retail's motion.lua, bit for bit (tests/run-vectors-motion.sh). The menu's defaults (1 each) are
 * the store's (locked_view.json idle_sway_strength, weapon_cant_strength, landing_dip_strength, in percent).
 * Full aim has none of the three (retail has no motion in full aim), normal aim (the shoulder aim) half.
 *  - TFP_MOTION_IDLE_SWAY: standing still, the weapon drifts by millimetres on x, y, z and pitch, on frequencies in
 *    irrational ratios (sqrt 3, 1/sqrt 2, the golden ratio) of TFP_IDLE_SWAY_HZ, so it never comes back to itself.
 *    Its clock is the sum of the update's dt (deterministic, no random numbers). Weighted by (1 - amplitude), eased
 *    on TFP_IDLE_SWAY_EASE_S, so the walking bob takes its place. The camera gets none of it (the camera_* answers
 *    are untouched: the Stable camera stays still).
 *  - TFP_MOTION_CANT: the weapon rolls towards a sideways move (TFP_CANT_DEG_PER_MS degrees per m/s of the eased
 *    right speed) and towards a turn (TFP_CANT_DEG_PER_TURN degrees per 90 deg/s), soft-limited by
 *    TFP_CANT_LIMIT_DEG * tanh(x / TFP_CANT_LIMIT_DEG), eased on TFP_CANT_EASE_S. Roll only, added to out.roll (the
 *    sprint's own roll is kept as it was). Positive roll is the weapon's top to the right (about the camera's forward
 *    axis, z up).
 *    The idle sway's and the cant's strengths reach the weapon eased on TFP_FEEL_EASE_S: a slider moved at once (100 to
 *    0) does not move the weapon at once.
 *  - TFP_MOTION_LANDING_DIP: a landing is an EVENT the model sees in the samples it already has (no read of its own).
 *    The vertical speed is filtered (TFP_LANDING_FILTER_S), so samples that alternate from frame to frame are one fall.
 *    A fall is watched from TFP_LANDING_FALLING_MS down; it lands when its filtered speed drops under TFP_LANDING_STOP
 *    of its fastest and stays there TFP_LANDING_END_S, if it came down at TFP_LANDING_MIN_SPEED m/s or more for
 *    TFP_LANDING_MIN_AIR_S or longer (so the game's one-frame drop at a vault's end and stairs are none) and was a
 *    free fall: at its fastest it was still speeding up downwards by TFP_LANDING_MIN_ACCEL m/s^2 or more (the filtered
 *    speed against a slower one, TFP_LANDING_TREND_S), which running down a slope at a steady speed is not. After a
 *    landing none for TFP_LANDING_REFRACTORY_S. out.landed says it, in that frame only.
 *    The dip: TFP_LANDING_DIP_M_PER_MS per m/s of the fall above TFP_LANDING_DIP_FROM_MS deep, times the strength at
 *    that landing (a slider moved later changes the next landing, not this one), on the impulse answer of three equal
 *    lags (TFP_LANDING_DIP_OMEGA): it starts from rest, is deepest after 2/omega, at its fastest 0.85 * depth * omega
 *    (0.41 m/s at the cap, under half the motion runtime's weapon jump guard, GUARD_SPEED 1 m/s: a dip is never
 *    softened, tests/motion_feel_runtime_test.c), and back within ~0.7 s. Close landings add up, never deeper than
 *    TFP_LANDING_DIP_CAP_M (the bound is enforced at each kick). out.dz carries it (weighted by the motion scale),
 *    out.camera_dz TFP_LANDING_DIP_CAMERA of it: wanted motion of the eye. The feel build does not hand the model's
 *    camera_* answers to the camera (nothing reads them), so the presented eye does not dip yet; where it is wired,
 *    the dip goes on after the continuity filter and is written on the Trace line as dip=, which
 *    tools/harness/trace.py takes off the eye before any judge reads it (tests/test_harness_round60_landing_dip.py).
 *    Its step changes by under half the continuity's measure in any frame (tests/motion_feel_test.c).
 * What the three keep (TfpMotionFeelState) outlives tfp_motion_math_configure (as shoulder and aim do, unless the
 * editor freeze is on): a slider moved in the middle of a dip lets it finish. */
enum { TFP_MOTION_IDLE_SWAY, TFP_MOTION_CANT, TFP_MOTION_LANDING_DIP, TFP_MOTION_FEEL_COUNT };
#define TFP_IDLE_SWAY_HZ .19
#define TFP_IDLE_SWAY_X_M .0011
#define TFP_IDLE_SWAY_Y_M .0006
#define TFP_IDLE_SWAY_Z_M .0013
#define TFP_IDLE_SWAY_PITCH_DEG .14
#define TFP_IDLE_SWAY_EASE_S .35
#define TFP_CANT_DEG_PER_MS 1.0
#define TFP_CANT_DEG_PER_TURN 3.0
#define TFP_CANT_LIMIT_DEG 10.0
#define TFP_CANT_EASE_S .12
#define TFP_FEEL_EASE_S .15
#define TFP_LANDING_FILTER_S .025
#define TFP_LANDING_TREND_S .12
#define TFP_LANDING_FALLING_MS 1.0
#define TFP_LANDING_MIN_SPEED 2.5
#define TFP_LANDING_MIN_AIR_S .12
#define TFP_LANDING_MIN_ACCEL 4.0
#define TFP_LANDING_STOP .4
#define TFP_LANDING_END_S .015
#define TFP_LANDING_REFRACTORY_S .35
#define TFP_LANDING_DIP_FROM_MS 2.0
#define TFP_LANDING_DIP_M_PER_MS .008
#define TFP_LANDING_DIP_CAP_M .04
#define TFP_LANDING_DIP_CAMERA .35
#define TFP_LANDING_DIP_OMEGA 12.0

/* Round 60: what the three keep between updates. strength: the idle sway's and the cant's strengths as they reach
 * the weapon (eased); idle_weight, turn_rate, cant: eased; dip, dip_b, dip_a: the dip's three lags (dip the weapon's,
 * all <= 0); vz_fast, vz_slow: the filtered vertical speed and its slower trend; the fall being watched: its fastest
 * (filtered) speed, how long, its downward acceleration at its fastest, how long it has been stopped; refractory: the
 * time left with no landing. */
typedef struct TfpMotionFeelState {
  double strength[TFP_MOTION_FEEL_COUNT], idle_weight, turn_rate, cant, dip, dip_b, dip_a;
  double vz_fast, vz_slow, fall_speed, fall_time, fall_accel, ended_time, refractory;
} TfpMotionFeelState;

typedef struct TfpMotionOptions {
  TfpMotionFlag enabled, editor_frozen, shoulder_aim_enabled;
  TfpMotionNumber scale, setting[TFP_MOTION_SETTING_COUNT];
  TfpMotionNumber feel[TFP_MOTION_FEEL_COUNT]; /* beyond retail (round 60); nil: unchanged */
} TfpMotionOptions;

typedef enum TfpMotionAds { TFP_MOTION_ADS_OTHER, TFP_MOTION_ADS_TRUE, TFP_MOTION_ADS_NUMBER } TfpMotionAds;
typedef struct TfpMotionSample {
  bool has_owner;
  uint64_t owner;
  double x, y, z, yaw, pitch;
  TfpMotionAds ads_kind;  /* sample.ads: true, a number (ads), or anything else (false, nil) */
  double ads;
  bool shoulder_aim, sprint, editor_frozen, frozen; /* each is retail's "== true" */
} TfpMotionSample;

typedef enum TfpMotionReset { TFP_MOTION_RESET_NONE /* false */, TFP_MOTION_RESET_INVALID_SAMPLE, TFP_MOTION_RESET_INVALID_DT,
  TFP_MOTION_RESET_EDITOR_FROZEN, TFP_MOTION_RESET_INITIAL, TFP_MOTION_RESET_OWNER_CHANGED, TFP_MOTION_RESET_TIME_GAP
} TfpMotionReset;
typedef enum TfpMotionRebase { TFP_MOTION_REBASE_NONE /* false */, TFP_MOTION_REBASE_TIME_GAP, TFP_MOTION_REBASE_DISCONTINUITY
} TfpMotionRebase;
const char *tfp_motion_reset_name(TfpMotionReset reset);    /* retail's text; "" for false */
const char *tfp_motion_rebase_name(TfpMotionRebase rebase);

typedef struct TfpMotionOutput {
  double dx, dy, dz, pitch, yaw, roll;
  bool has_camera; /* false on a reset answer: retail's zero() has no camera_* fields (nil) */
  double camera_dx, camera_dy, camera_dz, camera_pitch, camera_yaw, camera_roll;
  double weight, speed, phase, sprint_weight, shoulder_weight, bob_weight;
  bool sprint_target, sprint_held;
  TfpMotionReset reset;
  TfpMotionRebase rebased;
  /* round 60 (0 / false on a reset answer and with the three strengths 0): the idle sway's weight, the cant (rad,
   * already in roll), the weapon's landing dip (m, already in dz; the camera's share is in camera_dz), the landing
   * event of this frame and the fall's speed then (m/s). Round 66, for the log: idle_offset the length of the idle
   * sway's (x, y, z) added to the weapon (m, 0 with its strength 0), landing_depth the landing's kick depth (m, the
   * landing frame only) */
  double idle_weight, cant, dip, landing_speed, idle_offset, landing_depth;
  bool landed;
} TfpMotionOutput;

typedef struct TfpMotionMath {
  bool enabled, editor_frozen, shoulder_aim_enabled;
  double scale, setting[TFP_MOTION_SETTING_COUNT];
  bool has_previous;
  struct { uint64_t owner; double x, y, z, yaw, pitch; } previous;
  double phase, camera_phase, camera_look_x, camera_look_z, amplitude, sprint, sprint_hold, shoulder, aim;
  double look_x, look_z, right_speed, forward_speed;
  /* round 60. feel: the three strengths. idle_time: the idle sway's clock (the sum of dt; never reset). fs: cleared by
   * tfp_motion_math_reset, kept by tfp_motion_math_configure (unless the editor freeze is on). */
  double feel[TFP_MOTION_FEEL_COUNT], idle_time;
  TfpMotionFeelState fs;
} TfpMotionMath;

/* Motion.new(options). options NULL: none given. false with retail's text when
 * configure refuses (retail raises that text through assert). */
bool tfp_motion_math_init(TfpMotionMath *m, const TfpMotionOptions *options, const char **error);
/* self:configure(value). value NULL: "not a table". true, or false and *error
 * (for a bad setting *error is "Invalid motion setting: " and *setting names it,
 * else *setting is -1). As retail, shoulder_aim_enabled is taken before the
 * nine settings are checked, so a refusal for a setting can still change it. */
bool tfp_motion_math_configure(TfpMotionMath *m, const TfpMotionOptions *value, const char **error, int *setting);
void tfp_motion_math_reset(TfpMotionMath *m);
/* Round 60: only the three strengths of value->feel (nil: unchanged), checked as configure checks them, and nothing
 * reset: what the motion runtime calls when no other option changed. false with configure's text. */
bool tfp_motion_math_set_feel(TfpMotionMath *m, const TfpMotionOptions *value, const char **error);
void tfp_motion_math_clear_ads(TfpMotionMath *m);
/* self:update(sample, dt). sample NULL: "not a table". dt NaN also stands for "not a number". */
TfpMotionOutput tfp_motion_math_update(TfpMotionMath *m, const TfpMotionSample *sample, double dt);
#endif
