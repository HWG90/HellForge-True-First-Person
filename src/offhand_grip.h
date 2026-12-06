/* The support hand on the weapon's grip (round 23, 2026-11-24): a two-bone reach of the left arm of the first-person
 * rig, applied by the arm drive (src/arm_drive.c) to the 42 poses it is about to write. Pure maths: nothing here reads
 * the game or keeps a pointer. docs/design/specs/2026-11-24-offhand-grip.md has the why.
 *
 * Why it is needed. The game pins the third-person body's left hand on the weapon's left-hand grip node (name
 * 67C94E4B; on a foregrip or a vertical grip, the attachment's own node) in the world, also while the first-person rig
 * is the view and the gun hangs on the rig (retail grip_hand.lua's header, measured 2026-11-13/14; the retired mod's
 * capture of 120 frames has the body's hand rigidly 0.226 m from the rig's socket while the body sways). The arm drive
 * copies the body's arms onto the rig through one alignment, the one that puts the body's RIGHT hand's weapon socket on
 * the rig's socket. The body's left hand is not held by its right hand but by a gun that is somewhere else, so through
 * that alignment it lands 0.37 to 0.42 m and 12 to 19 degrees from the grip it holds (the same capture, every 15th
 * frame): by the receiver instead of under the barrel.
 *
 * What it does. In the frame of the rig's presentation root (node 7: X right, Y forward, Z up, the eye's axes), with
 * the drive's locals of the upper arm (node 10, a child of node 7), the forearm (12, of 10) and the hand (13, of 12):
 *   - the hand is to be at the target (the grip node as the drive draws the gun) with the target's turn: the full reach
 *     is solved each frame and a share of each joint's correction of it is in force (the shorter way round), eased in
 *     and out over EASE_S at the quickest, a smoothstep, slower where that would turn a joint by more than EASE_BUDGET
 *     of the frame's allowance;
 *   - the elbow is put in the plane of shoulder, target and a pole that points down and a little out (the rig's own left
 *     elbow hangs that way at the hip), kept from the previous frame's side where the target comes near the pole's line;
 *     each frame's reach swings the arm the least way from the last reach, and its twist about each bone goes to the
 *     body's at TWIST_DPS at most: anchored to the body's, so a long hold cannot wind the elbow and wrist up, and a body
 *     arm jittering frame to frame does not twist the drawn one;
 *   - the arm stretches to STRETCH of its length at most; where the grip is further, the shoulder comes forward along the
 *     line to it by the rest, up to SHOULDER of the arm's length (round 26: the drawn shoulder is the body's, carried by
 *     the right hand's alignment, and a fore-end or vertical grip is 1.0 to 1.15 arm lengths from it; the feel.52 hand
 *     stopped 0.03 to 0.106 m short, the most being (1.15 - 0.97) x 0.5899 m exactly). It moves SHOULDER_MPS at most;
 *   - each written joint's rotation turns from the previous frame's by at most TURN_DPS a second and TURN_CAP in one
 *     frame, so no joint can turn over by a flip of the solve; going away, it returns to the drive's pose at that rate;
 *   - a target further than SHIFT_M from where the body's pose put the hand, or than REACH times the arm's length from
 *     the shoulder (REACH_KEEP once held, so a grip swaying about the limit does not flicker), is not taken: the arm
 *     eases back to the body's pose (the reason says which). Once held, the hand's distance has a keep threshold too,
 *     SHIFT_KEEP_M, and is not asked at all while the caller says the body's own hand is pinned on the target (round 36b:
 *     walking, the copied hand swings away from a grip the game still pins the body's hand on).
 * The fingers are the body's (the drive copies them relative to the hand), shaped for the gun's own handguard; on an
 * attachment's grip node the drive closes them round the grip (round 36b, src/grip_fingers.h). */
#ifndef TFP_OFFHAND_GRIP_H
#define TFP_OFFHAND_GRIP_H
#include "arm_graft.h"

/* Joints of the drive's map (src/arm_graft.h: joint i is rig node 10 + i for the arms). */
enum { TFP_OG_UPPER = 0, TFP_OG_FORE = 2, TFP_OG_HAND = 3 };
#define TFP_OG_EASE_S .15       /* weight 0 to 1 and back at the quickest: the retail module's EASE */
#define TFP_OG_EASE_BUDGET .5   /* the ease turns no joint by more than this share of the frame's allowance (round 26) */
#define TFP_OG_TURN_DPS 720.0   /* a written joint turns by at most this many degrees a second... */
#define TFP_OG_TURN_CAP 30.0    /* ...and never by more than this in one frame */
#define TFP_OG_TWIST_DPS 90.0   /* a held reach's twist about each bone goes to the body's at this many degrees a second */
#define TFP_OG_STRETCH .97      /* the arm is never straighter than this share of its length */
#define TFP_OG_REACH 1.15       /* a target further from the shoulder than this share of the arm's length is out of reach */
#define TFP_OG_REACH_KEEP 1.18  /* ...and one held already is let go only beyond this share (round 26) */
#define TFP_OG_SHOULDER .21     /* the shoulder comes forward by at most this share of the arm's length (round 26) */
#define TFP_OG_SHOULDER_MPS .6  /* ...moving by at most this many metres a second */
#define TFP_OG_RELEASE_MPS 1.3  /* endpoint speed during a captured reload reach and its handoff */
#define TFP_OG_SHIFT_M .60      /* a target further than this from the hand the body's pose drew is not taken... */
#define TFP_OG_SHIFT_KEEP_M .75 /* ...and one held already is let go only beyond this (round 36b; not asked while pinned) */
#define TFP_OG_PI 3.14159265358979323846

/* The magazine animation can bring the wrist back past the fitted
 * grip before clearing the reload flag. Watch for a sustained departure
 * and an approach to the grip, then allow the usual drawn reach. A
 * new departure yields to the animation again. */
typedef struct TfpReloadGrip {
  uint64_t tick;
  unsigned away;
  float gap;
  bool returning;
} TfpReloadGrip;

#define TFP_RELOAD_GRIP_APPROACH_M .105f

/* Allow a longer fitted reach once the wrist is also near its sampled
 * native carry position. This filters out close passes during magazine work. */
static inline float tfp_reload_grip_approach(float home, float carry_gap) {
  return carry_gap >= 0 && carry_gap <= .09f && isfinite(home)
      ? fmaxf(TFP_RELOAD_GRIP_APPROACH_M, fminf(.16f, home - .01f))
      : TFP_RELOAD_GRIP_APPROACH_M;
}

/* With the hand off the rifle, the measured target can be the bare node.
 * A chambered return near native carry may reach the node's learned radius
 * before reaching the radius measured with the palm correction applied. */
static inline float tfp_reload_node_approach(float approach, float node_home, float carry_gap) {
  if (!isfinite(node_home) || node_home <= 0 || !(carry_gap >= 0 && carry_gap <= .06f)) return approach;
  return fmaxf(approach, fminf(.16f, node_home + .002f));
}

static inline bool tfp_reload_grip_return(TfpReloadGrip *s, bool reloading, uint64_t tick, float gap, float approach, bool at_carry) {
  if (!reloading || !tick || !isfinite(gap) || gap < 0) {
    *s = (TfpReloadGrip){0};
    return false;
  }
  if (tick < s->tick || tick - s->tick > 80) *s = (TfpReloadGrip){0};
  const unsigned elapsed = s->tick ? (unsigned)(tick - s->tick) : 0;
  /* A fitted hold rotates with the animated arm. It can pass the release
   * radius even as the native wrist arrives at its learned carry position. */
  if (s->returning && gap > .17f && !at_carry) {
    s->returning = false;
    s->away = 0;
  } else if (tick == s->tick) {
    /* Repeated draws share the update clock. Keep the previous timed
     * sample so the next update can still recognize an approach. */
    return s->returning;
  }
  if (!s->returning) {
    if (s->away < 100)
      s->away = gap >= .28f && s->gap >= .28f ? s->away + elapsed : 0;
    else if (elapsed && gap <= approach && gap < s->gap)
      s->returning = true;
  }
  s->tick = tick;
  s->gap = gap;
  return s->returning;
}

typedef enum {
  TFP_RELOAD_GRIP_IDLE,
  TFP_RELOAD_GRIP_ACQUIRING,
  TFP_RELOAD_GRIP_RETAINED,
  TFP_RELOAD_GRIP_RELEASED
} TfpReloadGripRetention;

#define TFP_RELOAD_GRIP_ENTER_M .055f

/* Distance of the native wrist from the segment joining its settled carry
 * position to a fixed forward grip. All three distances use receiver space.
 * At either end, use distance to the endpoint. */
static inline float tfp_reload_support_path_gap(float span, float from_rest, float from_grip) {
  if (!isfinite(span) || span <= 0 || !isfinite(from_rest) || from_rest < 0 ||
      !isfinite(from_grip) || from_grip < 0) return INFINITY;
  const float along = (span * span + from_rest * from_rest - from_grip * from_grip) / (2 * span);
  if (along <= 0) return from_rest;
  if (along >= span) return from_grip;
  return sqrtf(fmaxf(0, from_rest * from_rest - along * along));
}

/* Some reloads move the magazine with the other hand. Carry an already
 * settled grip into that action while the native wrist stays near it.
 * A departure irrevocably hands the current reload to the return cue. */
static inline bool tfp_reload_retain_grip(TfpReloadGripRetention *s, bool reloading, bool settled, float gap) {
  if (!reloading) {
    *s = TFP_RELOAD_GRIP_IDLE;
    return false;
  }
  const float limit = *s == TFP_RELOAD_GRIP_RETAINED ? .075f : TFP_RELOAD_GRIP_ENTER_M;
  if (*s != TFP_RELOAD_GRIP_RELEASED && settled && gap >= 0 && gap <= limit) {
    *s = TFP_RELOAD_GRIP_RETAINED;
    return true;
  }
  *s = TFP_RELOAD_GRIP_RELEASED;
  return false;
}

typedef struct TfpReloadCapture {
  uint64_t started;
  bool cue;
} TfpReloadCapture;

/* Give each recovery cue one attempt. Releasing the reload flag can
 * leave a few frames of reach, but loss of the target, another action,
 * or a reach that stalls must hand back to the ordinary blend. */
static inline bool tfp_reload_capture(TfpReloadCapture *s, bool cue, bool eligible, bool settled, uint64_t tick) {
  if (cue && !s->cue && eligible && !settled) s->started = tick;
  s->cue = cue;
  if (!eligible || settled || tick < s->started || tick - s->started >= 350) s->started = 0;
  return s->started != 0;
}

/* What a frame did (TfpOffhandResult.reason). */
enum {
  TFP_OG_IDLE = 0,     /* nothing wanted and nothing left to undo: the poses are the drive's, untouched */
  TFP_OG_HELD,         /* the hand is on the target at full weight */
  TFP_OG_EASING,       /* on its way to the target or back to the body's pose */
  TFP_OG_NO_TARGET,    /* wanted, but no target this frame: easing back */
  TFP_OG_OUT_OF_REACH, /* the target is beyond REACH (REACH_KEEP once held) of the arm's length from the shoulder */
  TFP_OG_TOO_FAR,      /* the target is more than SHIFT_M (SHIFT_KEEP_M once held, unpinned) from the hand the body's pose drew */
  TFP_OG_NOT_RIGID,    /* a pose was not rigid or a bone has no length: nothing was changed this frame */
  TFP_OG_REASONS
};
typedef struct TfpOffhand {
  bool active;            /* a correction is in the poses (not all three are none, or the shoulder is moved) */
  double weight, eased;   /* 0..1: the ease's progress, and the share of the reach in force (its smoothstep, or slower) */
  double c[3][3][3];      /* the corrections of the upper arm, forearm and hand: local rotation = c x the drive's */
  double o[3][3][3];      /* the local rotations written last frame (while active) */
  double shift[3];        /* the shoulder's move in force, in node 7's frame */
  bool has_side;
  double side[3];         /* the elbow's side of the last solve, for continuity */
  bool has_full, reaching;
  double full[3][3][3];   /* the last full reach: the three local rotations, and the shoulder's move */
  double full_shift[3];
  bool has_body;
  double body[3][3][3];   /* the drive's local rotations last frame */
  bool pinned;            /* set by the caller each frame: the body's own hand is on the target (the game pins it there);
                           * once held, the drawn hand's distance from the target is then not asked (round 36b) */
  bool release_with_animation; /* yield to the native magazine reach while removing the fitted grip correction */
  bool track_target;      /* follow a confirmed first-person grip directly once the hand is fully planted */
  bool limit_raise_anchor; /* solve from the shoulder position attainable on this fitted draw */
  bool pace_shoulder;     /* use the last drawn shoulder when the native pose moves under a fitted reach */
  bool advancing_raise; /* still acquiring a grip that started beyond the shoulder's current reach */
  bool share_reach_progress; /* pace the three rotations together during a fitted reach */
  bool native_carry_return; /* fitted hip reload ended and the native wrist has reached carry */
  bool has_carry_wrist;
  double carry_wrist[3][3]; /* presented wrist rotation in the fitted grip frame */
  double shoulder_return_s; /* time spent closing the final fitted shoulder gap */
  bool freeze_return;      /* use the three joint poses captured at the start of this reload recovery */
  bool return_frozen, return_owned;
  double written_position[3][3];
  TfpGraftMatrix return_base[3];
  bool pose_pole;         /* set by the caller each frame (round 70): the elbow bends to the side the given pose has it on (the
                           * game's own elbow, for the reach with Animated arms off), not to the fixed pole */
  bool has_anchor;        /* set by the caller each frame (round 70): the arm hangs from `anchor` (node 7's frame), not from the
                           * pose's own shoulder: the upper arm's position is moved there (eased with the reach, SHOULDER_MPS at
                           * most), and the reach is measured and solved from it. The pose's own elbow side (pose_pole) is still
                           * taken from the pose's own shoulder */
  double anchor[3];
  bool has_pole;          /* set by the caller each frame (round 70): the elbow bends towards `pole` (a direction in node 7's
                           * frame; the caller's "down and a little out" seen from the eye), before pose_pole and the fixed pole */
  double pole[3];
} TfpOffhand;
typedef struct TfpOffhandResult {
  unsigned reason;        /* TFP_OG_* */
  bool cut;               /* a joint or the shoulder was held back by its limit this frame */
  float weight;           /* the share of the reach in force */
  float to_target_m;      /* the hand as written from the target; 0 without a target */
  float shift_m;          /* the hand as written from where the drive's pose had it */
  bool raise_anchor_limited, carry_wrist_limited;
  bool shoulder_limited, endpoint_limited; /* limits applied on this solve */
  float shoulder_m;       /* the shoulder as written from the drive's */
  float reach_share;      /* the target from the drive's shoulder, in arm lengths; 0 without a target */
  float step_degrees;     /* the largest turn of any of the three written joints from the previous frame */
  float limit_degrees;    /* what that turn was allowed to be this frame */
  float body_degrees;     /* the largest turn of the drive's own three joints from the previous frame */
} TfpOffhandResult;

typedef struct { double r[3][3], p[3]; } TfpOgFrame; /* rows are the axes; a point is (local row) x r + p */

static inline TfpOgFrame tfp_og_frame(const TfpGraftMatrix *m) {
  TfpOgFrame f;
  for (unsigned i = 0; i < 3; ++i) {
    for (unsigned j = 0; j < 3; ++j) f.r[i][j] = m->values[4 * i + j];
    f.p[i] = m->values[12 + i];
  }
  return f;
}
static inline void tfp_og_rmul(const double a[3][3], const double b[3][3], double out[3][3]) {
  double t[3][3];
  for (unsigned i = 0; i < 3; ++i)
    for (unsigned j = 0; j < 3; ++j) t[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
  memcpy(out, t, sizeof t);
}
static inline void tfp_og_rmul_t(const double a[3][3], const double b[3][3], double out[3][3]) { /* a x b transposed */
  double t[3][3];
  for (unsigned i = 0; i < 3; ++i)
    for (unsigned j = 0; j < 3; ++j) t[i][j] = a[i][0] * b[j][0] + a[i][1] * b[j][1] + a[i][2] * b[j][2];
  memcpy(out, t, sizeof t);
}
/* a then b: a's local frame placed in b's */
static inline TfpOgFrame tfp_og_then(const TfpOgFrame *a, const TfpOgFrame *b) {
  TfpOgFrame out;
  tfp_og_rmul(a->r, b->r, out.r);
  for (unsigned j = 0; j < 3; ++j) out.p[j] = a->p[0] * b->r[0][j] + a->p[1] * b->r[1][j] + a->p[2] * b->r[2][j] + b->p[j];
  return out;
}
static inline double tfp_og_dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static inline double tfp_og_len(const double a[3]) { return sqrt(tfp_og_dot(a, a)); }
static inline void tfp_og_cross(const double a[3], const double b[3], double out[3]) {
  const double t[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
  memcpy(out, t, sizeof t);
}
static inline void tfp_og_sub(const double a[3], const double b[3], double out[3]) { for (unsigned i = 0; i < 3; ++i) out[i] = a[i] - b[i]; }
/* Radians between two rotations: atan2 of the sine (the skew part of a b^T) and the cosine (its trace), so that a few
 * parts in a million of float rounding read as that, not as the tenths of a degree an arccosine near 1 makes of them. */
static inline double tfp_og_angle(const double a[3][3], const double b[3][3]) {
  double m[3][3];
  for (unsigned i = 0; i < 3; ++i)
    for (unsigned j = 0; j < 3; ++j) m[i][j] = tfp_og_dot(a[i], b[j]);
  const double v[3] = {m[1][2] - m[2][1], m[2][0] - m[0][2], m[0][1] - m[1][0]};
  return atan2(tfp_og_len(v) / 2, (m[0][0] + m[1][1] + m[2][2] - 1) / 2);
}
/* A rotation as a unit quaternion and back. The pair is all this file needs of a convention: of_q(q_of(m)) is m. */
static inline void tfp_og_q_of(const double m[3][3], double q[4]) {
  const double trace = m[0][0] + m[1][1] + m[2][2];
  if (trace > 0) {
    const double s = 2 * sqrt(1 + trace);
    q[3] = s / 4, q[0] = (m[1][2] - m[2][1]) / s, q[1] = (m[2][0] - m[0][2]) / s, q[2] = (m[0][1] - m[1][0]) / s;
  } else {
    int i = m[0][0] >= m[1][1] ? 0 : 1;
    if (m[2][2] > m[i][i]) i = 2;
    const int j = (i + 1) % 3, k = (i + 2) % 3;
    const double s = 2 * sqrt(1 + m[i][i] - m[j][j] - m[k][k]);
    q[i] = s / 4, q[j] = (m[i][j] + m[j][i]) / s, q[k] = (m[i][k] + m[k][i]) / s, q[3] = (m[j][k] - m[k][j]) / s;
  }
  const double n = sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
  for (unsigned i = 0; i < 4; ++i) q[i] /= n;
}
static inline void tfp_og_of_q(const double q[4], double m[3][3]) {
  const double x = q[0], y = q[1], z = q[2], w = q[3];
  m[0][0] = 1 - 2 * (y * y + z * z), m[0][1] = 2 * (x * y + w * z), m[0][2] = 2 * (x * z - w * y);
  m[1][0] = 2 * (x * y - w * z), m[1][1] = 1 - 2 * (x * x + z * z), m[1][2] = 2 * (y * z + w * x);
  m[2][0] = 2 * (x * z + w * y), m[2][1] = 2 * (y * z - w * x), m[2][2] = 1 - 2 * (x * x + y * y);
}
/* The share `f` of rotation `m`, the shorter way round (a quaternion and its negation are one rotation: the sign is
 * chosen, never inherited, so no blend can go the long way). */
static inline void tfp_og_part(const double m[3][3], double f, double out[3][3]) {
  double q[4];
  tfp_og_q_of(m, q);
  if (q[3] < 0) for (unsigned i = 0; i < 4; ++i) q[i] = -q[i];
  const double half = acos(q[3] > 1 ? 1 : q[3]), s = sin(half);
  if (s < 1e-12) { memset(out, 0, 9 * sizeof(double)), out[0][0] = out[1][1] = out[2][2] = 1; return; }
  const double turned = sin(f * half) / s;
  const double r[4] = {q[0] * turned, q[1] * turned, q[2] * turned, cos(f * half)};
  tfp_og_of_q(r, out);
}
/* from moved towards to by at most `limit` radians: (to from^T)^share x from. Returns the angle moved; *held: it was
 * cut short. */
static inline double tfp_og_towards(const double from[3][3], const double to[3][3], double limit, double out[3][3], bool *held) {
  double rel[3][3];
  const double angle = tfp_og_angle(to, from);
  *held = angle > limit;
  if (!*held) { memcpy(out, to, 9 * sizeof(double)); return angle; }
  tfp_og_rmul_t(to, from, rel);
  double part[3][3];
  tfp_og_part(rel, limit / angle, part);
  tfp_og_rmul(part, from, out);
  return limit;
}
/* Keep the palm from turning away as the wrist closes on a fitted grip
 * after a hip reload. Only the final hand orientation is presented this way.
 * The magazine animation, elbow and wrist position use the ordinary solve. */
static inline bool tfp_og_present_carry_wrist(TfpOffhand *s, TfpGraftMatrix arm[3],
                                              const TfpGraftMatrix *mount, double seconds, double to_target_m) {
  const TfpOgFrame upper = tfp_og_frame(&arm[0]), fore = tfp_og_frame(&arm[1]);
  const TfpOgFrame hand = tfp_og_frame(&arm[2]), grip = tfp_og_frame(mount);
  double parent[3][3], wrist[3][3], relative[3][3];
  tfp_og_rmul(fore.r, upper.r, parent);
  tfp_og_rmul(hand.r, parent, wrist);
  tfp_og_rmul_t(wrist, grip.r, relative);
  bool limited = false;
  if (s->has_carry_wrist) {
    const double dt = seconds >= 0 && seconds <= .25 ? seconds : 0;
    double shown[3][3];
    double limit = 200 * (TFP_OG_PI / 180) * dt;
    /* Ease out the angular limit over the last 30 mm of the solved reach.
     * At contact the palm takes the fitted orientation on the same draw. */
    if (dt > 0 && to_target_m < .030) {
      const double x = fmax(0, to_target_m / .030);
      const double share = x * x * (3 - 2 * x);
      const double angle = tfp_og_angle(relative, s->carry_wrist);
      limit = angle - share * fmax(0, angle - limit);
    }
    tfp_og_towards(s->carry_wrist, relative, limit, shown, &limited);
    memcpy(relative, shown, sizeof relative);
    if (limited) {
      tfp_og_rmul(relative, grip.r, wrist);
      tfp_og_rmul_t(wrist, parent, wrist);
      for (unsigned axis = 0; axis < 3; ++axis)
        for (unsigned j = 0; j < 3; ++j) arm[2].values[4 * axis + j] = (float)wrist[axis][j];
    }
  }
  memcpy(s->carry_wrist, relative, sizeof relative);
  s->has_carry_wrist = true;
  return limited;
}
/* Each axis (row) turned about `axis` (unit) by `angle` radians, as a world rotation turns a vector. */
static inline void tfp_og_turn_rows(double r[3][3], const double axis[3], double angle) {
  const double c = cos(angle), s = sin(angle);
  for (unsigned i = 0; i < 3; ++i) {
    double v[3], k[3];
    memcpy(v, r[i], sizeof v);
    tfp_og_cross(axis, v, k);
    const double along = tfp_og_dot(axis, v) * (1 - c);
    for (unsigned j = 0; j < 3; ++j) r[i][j] = v[j] * c + k[j] * s + axis[j] * along;
  }
}
static inline void tfp_og_turn_vector(double v[3], const double axis[3], double angle) {
  double r[3][3] = {{v[0], v[1], v[2]}};
  tfp_og_turn_rows(r, axis, angle);
  memcpy(v, r[0], 3 * sizeof(double));
}
/* The turn that takes direction u onto direction v: axis and angle. */
static inline void tfp_og_arc(const double u[3], const double v[3], double axis[3], double *angle) {
  double c[3];
  tfp_og_cross(u, v, c);
  const double s = tfp_og_len(c), d = tfp_og_dot(u, v);
  *angle = atan2(s, d);
  if (s > 1e-12) { for (unsigned i = 0; i < 3; ++i) axis[i] = c[i] / s; return; }
  /* parallel or opposite: any axis across u */
  const double x[3] = {1, 0, 0}, y[3] = {0, 1, 0};
  tfp_og_cross(u, fabs(u[0]) < .9 ? x : y, axis);
  const double n = tfp_og_len(axis);
  for (unsigned i = 0; i < 3; ++i) axis[i] = n > 0 ? axis[i] / n : i == 2;
}
static inline bool tfp_og_frame_ok(const TfpGraftMatrix *m) { return tfp_graft_rigid(m); }

static inline void tfp_og_identity(double m[3][3]) { memset(m, 0, 9 * sizeof(double)), m[0][0] = m[1][1] = m[2][2] = 1; }
static inline bool tfp_og_is_identity(const double m[3][3]) {
  for (unsigned i = 0; i < 3; ++i)
    for (unsigned j = 0; j < 3; ++j)
      if (m[i][j] != (i == j)) return false;
  return true;
}
static inline void tfp_offhand_reset(TfpOffhand *s) {
  memset(s, 0, sizeof *s);
  for (unsigned j = 0; j < 3; ++j) tfp_og_identity(s->c[j]);
}
/* The upper arm and forearm (world rotations ru, rf, turned in place) swung so the elbow is at E2 and the hand at H2,
 * each by the shortest arc from where they were: the upper arm (carrying the forearm) onto the elbow, then the forearm
 * onto the hand. elbow, hand: the drive's local positions of the forearm (in the upper arm) and the hand (in the forearm). */
static inline void tfp_og_swing(double ru[3][3], double rf[3][3], const double elbow[3], const double hand[3], const double S2[3],
                                const double E2[3], const double H2[3]) {
  double es[3], v[3], e2s[3], h2e[3], axis[3], angle;
  for (unsigned j = 0; j < 3; ++j) es[j] = elbow[0] * ru[0][j] + elbow[1] * ru[1][j] + elbow[2] * ru[2][j];
  for (unsigned j = 0; j < 3; ++j) v[j] = hand[0] * rf[0][j] + hand[1] * rf[1][j] + hand[2] * rf[2][j];
  tfp_og_sub(E2, S2, e2s);
  tfp_og_arc(es, e2s, axis, &angle);
  tfp_og_turn_rows(ru, axis, angle), tfp_og_turn_rows(rf, axis, angle), tfp_og_turn_vector(v, axis, angle);
  tfp_og_sub(H2, E2, h2e);
  tfp_og_arc(v, h2e, axis, &angle);
  tfp_og_turn_rows(rf, axis, angle);
}
/* Round 70: where the reach's elbow will be for a hand at P from a shoulder at S (the same stretch and shoulder rule as the
 * full reach, the elbow bent towards `pole` across the reach; no last side): for the caller's choice of the hand's turn before
 * the reach is solved (src/grip_hold.h). false: P on the shoulder. */
static inline bool tfp_og_elbow_at(const double S[3], const double P[3], double a, double b, const double pole[3], double E[3]) {
  double to[3], dir[3], side[3];
  tfp_og_sub(P, S, to);
  const double dist = tfp_og_len(to);
  if (!(dist > 1e-6) || !(a > 1e-6) || !(b > 1e-6)) return false;
  for (unsigned i = 0; i < 3; ++i) dir[i] = to[i] / dist;
  const double most = (a + b) * TFP_OG_STRETCH, forward = fmin(fmax(dist - most, 0), (a + b) * TFP_OG_SHOULDER);
  const double reach = fmax(fabs(a - b) + 1e-4, fmin(dist - forward, most));
  const double h = tfp_og_dot(pole, dir);
  for (unsigned i = 0; i < 3; ++i) side[i] = pole[i] - dir[i] * h;
  double n = tfp_og_len(side);
  if (n < 1e-6) {
    double angle;
    tfp_og_arc(dir, dir, side, &angle);
    tfp_og_cross(dir, side, side);
    n = tfp_og_len(side);
  }
  const double along = (a * a - b * b + reach * reach) / (2 * reach), up = sqrt(fmax(0, a * a - along * along));
  for (unsigned i = 0; i < 3; ++i) E[i] = S[i] + dir[i] * (forward + along) + side[i] / n * up;
  return true;
}

/* Compare the solved elbow to the preceding pose. A moving wrist can
 * spend part of the elbow's allowance before the guides advance. The
 * solve always aims for the new wrist. */
static inline bool tfp_og_limit_return_guide_from(const double current[2][3], double next[2][3], const double wrist[3],
                                                  const double previous_wrist[3], double upper, double fore, double limit) {
  double before[3], after[3], pole[3], difference[3];
  tfp_og_sub(current[1], current[0], pole);
  if (!tfp_og_elbow_at(current[0], previous_wrist, upper, fore, pole, before)) return false;
  tfp_og_sub(next[1], next[0], pole);
  if (!tfp_og_elbow_at(next[0], wrist, upper, fore, pole, after)) return false;
  tfp_og_sub(after, before, difference);
  if (tfp_og_len(difference) <= limit) return false;

  double low = 0, high = 1;
  for (unsigned i = 0; i < 7; ++i) {
    const double share = (low + high) * .5;
    double guide[2][3];
    for (unsigned point = 0; point < 2; ++point)
      for (unsigned axis = 0; axis < 3; ++axis)
        guide[point][axis] = current[point][axis] + (next[point][axis] - current[point][axis]) * share;
    tfp_og_sub(guide[1], guide[0], pole);
    const bool solved = tfp_og_elbow_at(guide[0], wrist, upper, fore, pole, after);
    tfp_og_sub(after, before, difference);
    if (solved && tfp_og_len(difference) <= limit) low = share;
    else high = share;
  }
  for (unsigned point = 0; point < 2; ++point)
    for (unsigned axis = 0; axis < 3; ++axis)
      next[point][axis] = current[point][axis] + (next[point][axis] - current[point][axis]) * low;
  return true;
}
static inline bool tfp_og_limit_return_guide(const double current[2][3], double next[2][3], const double wrist[3],
                                             double upper, double fore, double limit) {
  return tfp_og_limit_return_guide_from(current, next, wrist, wrist, upper, fore, limit);
}
/* The full reach of the hand onto target T: the three local rotations; the shoulder forward along the line to T by
 * what the arm lacks at STRETCH, up to SHOULDER of its length. The bones point where the reach puts them; the twist
 * about each is the body's (the drive's pose swung onto the reach, as main solved it), reached from the last full
 * reach's at TWIST_DPS at most (`twist`: radians this frame). Carried over whole from frame to frame, a grip circling
 * the shoulder left a little twist behind on every loop and the elbow and wrist wound up while the hand stayed on the
 * grip (review of round 26: 37 -> 173 degrees in 1000 one-second 3 cm loops); taken whole from the body, a body arm
 * jittering by 10 degrees a frame twisted the drawn arm by 12 in a frame. */
static inline void tfp_og_full(TfpOffhand *s, const TfpOgFrame L[3], const double S[3], const double S_pose[3], const double E[3], double a, double b,
                               const TfpOgFrame *T, double twist, double stretch) {
  double to[3], dir[3], hint[3] = {-.35, -.15, -.92}, side[3];
  tfp_og_sub(T->p, S, to);
  const double dist = tfp_og_len(to);
  if (!(dist > 1e-6)) return; /* on the shoulder: the last full reach stays */
  for (unsigned i = 0; i < 3; ++i) dir[i] = to[i] / dist;
  const double most = (a + b) * stretch, forward = fmin(fmax(dist - most, 0), (a + b) * TFP_OG_SHOULDER);
  const double reach = fmax(fabs(a - b) + 1e-4, fmin(dist - forward, most));
  double S2[3];
  for (unsigned i = 0; i < 3; ++i) S2[i] = S[i] + dir[i] * forward;
  /* the pole, across the reach; the last side keeps it where the pole comes near the reach's line. Round 70: with pose_pole
   * the pole is the pose's own elbow (from the shoulder), where it stands off the reach's line by a fifth of its length or
   * more: the game's elbow hangs below and out from its shoulder, and an arm bent that way comes from the shoulder as the
   * game's does. The fixed pole was set for the drive's copy of the body; on the game's own first-person pose with the gun
   * moved into view it put the elbow across, under the gun (round 69's picture). */
  if (s->has_pole && tfp_og_len(s->pole) > 1e-6) memcpy(hint, s->pole, sizeof hint);
  else if (s->pose_pole) {
    double es[3];
    tfp_og_sub(E, S_pose, es);
    const double en = tfp_og_len(es), on = tfp_og_dot(es, dir);
    double off[3];
    for (unsigned i = 0; i < 3; ++i) off[i] = es[i] - dir[i] * on;
    if (en > 1e-4 && tfp_og_len(off) > .2 * en) memcpy(hint, es, sizeof hint);
  }
  const double hn = tfp_og_len(hint);
  for (unsigned i = 0; i < 3; ++i) hint[i] /= hn;
  const double h = tfp_og_dot(hint, dir);
  for (unsigned i = 0; i < 3; ++i) side[i] = hint[i] - dir[i] * h;
  if (s->has_side) {
    const double p = tfp_og_dot(s->side, dir);
    for (unsigned i = 0; i < 3; ++i) side[i] += .25 * (s->side[i] - dir[i] * p);
  }
  double n = tfp_og_len(side);
  if (n < 1e-6) { /* along the pole with nothing before: any side across the reach */
    double angle;
    tfp_og_arc(dir, dir, side, &angle);
    tfp_og_cross(dir, side, side);
    n = tfp_og_len(side);
  }
  for (unsigned i = 0; i < 3; ++i) side[i] /= n;
  memcpy(s->side, side, sizeof side), s->has_side = true;
  const double along = (a * a - b * b + reach * reach) / (2 * reach), up = sqrt(fmax(0, a * a - along * along));
  double E2[3], H2[3], ru[3][3], rf[3][3];
  for (unsigned i = 0; i < 3; ++i) E2[i] = S2[i] + dir[i] * along + side[i] * up, H2[i] = S2[i] + dir[i] * reach;
  /* the body's twist: the drive's pose swung onto the reach */
  memcpy(ru, L[0].r, sizeof ru);
  tfp_og_rmul(L[1].r, ru, rf);
  tfp_og_swing(ru, rf, L[1].p, L[2].p, S2, E2, H2);
  if (s->has_full) {
    /* the last full reach swung onto this one, its twist turned towards the body's by `twist` at most (the two differ
     * only by a turn about each bone, so the bones stay where the reach puts them) */
    double cu[3][3], cf[3][3], tu[3][3], tf[3][3];
    bool held;
    memcpy(cu, s->full[0], sizeof cu);
    tfp_og_rmul(s->full[1], cu, cf);
    tfp_og_swing(cu, cf, L[1].p, L[2].p, S2, E2, H2);
    tfp_og_towards(cu, ru, twist, tu, &held);
    tfp_og_towards(cf, rf, twist, tf, &held);
    memcpy(ru, tu, sizeof ru), memcpy(rf, tf, sizeof rf);
  }
  memcpy(s->full[0], ru, sizeof ru);
  tfp_og_rmul_t(rf, ru, s->full[1]);
  tfp_og_rmul_t(T->r, rf, s->full[2]);
  for (unsigned i = 0; i < 3; ++i) s->full_shift[i] = s->has_anchor ? S2[i] - S_pose[i] : dir[i] * forward; /* round 70: and to the anchor */
  s->has_full = true;
}
static inline bool tfp_og_within_endpoint_step(const TfpOgFrame pose[3], const TfpOgFrame *elbow,
                                               const TfpOgFrame *wrist, double limit) {
  const TfpOgFrame next_elbow = tfp_og_then(&pose[1], &pose[0]);
  const TfpOgFrame next_wrist = tfp_og_then(&pose[2], &next_elbow);
  double d[3];
  tfp_og_sub(next_elbow.p, elbow->p, d);
  if (tfp_og_len(d) > limit) return false;
  tfp_og_sub(next_wrist.p, wrist->p, d);
  return tfp_og_len(d) <= limit;
}

/* During capture the three bone rotations can reinforce each other.
 * Check their actual endpoint step before shortening the pose. */
static inline bool tfp_og_bound_captured_step(const TfpOffhand *s, double next[3][3][3], double position[3][3],
                                              double limit, double *most) {
  TfpOgFrame previous[3], proposed[3], accepted[3];
  for (unsigned j = 0; j < 3; ++j) {
    memcpy(previous[j].r, s->o[j], sizeof previous[j].r);
    memcpy(previous[j].p, s->written_position[j], sizeof previous[j].p);
    memcpy(proposed[j].r, next[j], sizeof proposed[j].r);
    memcpy(proposed[j].p, position[j], sizeof proposed[j].p);
  }
  const TfpOgFrame elbow = tfp_og_then(&previous[1], &previous[0]);
  const TfpOgFrame wrist = tfp_og_then(&previous[2], &elbow);
  if (tfp_og_within_endpoint_step(proposed, &elbow, &wrist, limit)) return false;

  double angles[3], delta[3][3];
  for (unsigned j = 0; j < 3; ++j) {
    angles[j] = tfp_og_angle(previous[j].r, proposed[j].r);
    tfp_og_sub(proposed[j].p, previous[j].p, delta[j]);
  }
  memcpy(accepted, previous, sizeof accepted);
  double low = 0, high = 1;
  for (unsigned attempt = 0; attempt < 8; ++attempt) {
    const double fraction = .5 * (low + high);
    TfpOgFrame sample[3];
    for (unsigned j = 0; j < 3; ++j) {
      bool held;
      tfp_og_towards(previous[j].r, proposed[j].r, fraction * angles[j], sample[j].r, &held);
      for (unsigned i = 0; i < 3; ++i) sample[j].p[i] = previous[j].p[i] + fraction * delta[j][i];
    }
    if (tfp_og_within_endpoint_step(sample, &elbow, &wrist, limit)) {
      low = fraction;
      memcpy(accepted, sample, sizeof accepted);
    } else high = fraction;
  }
  for (unsigned j = 0; j < 3; ++j) {
    memcpy(next[j], accepted[j].r, sizeof accepted[j].r);
    memcpy(position[j], accepted[j].p, sizeof accepted[j].p);
  }
  *most = low * fmax(angles[0], fmax(angles[1], angles[2]));
  return true;
}

/* One frame. upper, fore, hand: the drive's locals of rig nodes 10, 12, 13 (of node 7, 10 and 12), changed in place
 * when a correction is in force (the three rotations, and the upper arm's position by the shoulder's move). target:
 * the grip in node 7's frame, NULL for none. wanted: the hand is to be on the target (the caller's conditions:
 * switched on, the body's hand on that grip, not one-handed; aiming as well since round 36b). seconds: since the previous frame
 * (0: no blend progress; an already planted hand can still follow the current mount). */
static inline TfpOffhandResult tfp_offhand_step(TfpOffhand *s, TfpGraftMatrix *upper, TfpGraftMatrix *fore, TfpGraftMatrix *hand,
                                                const TfpGraftMatrix *target, bool wanted, double seconds) {
  TfpOffhandResult out = {.reason = TFP_OG_IDLE};
  if (!(seconds >= 0) || seconds > .25) seconds = 0; /* a NaN, a clock that ran back, a long pause: no step */
  if (!s->native_carry_return || !wanted || !target) s->shoulder_return_s = 0;
  const bool capture = s->freeze_return && !s->return_frozen;
  /* The native animation already moved during the interval that ends
   * at capture. Show the captured pose before advancing the reach. */
  if (capture) seconds = 0;
  const double limit = fmin(TFP_OG_TURN_DPS * seconds, TFP_OG_TURN_CAP) * (TFP_OG_PI / 180);
  out.limit_degrees = (float)(limit * 180 / TFP_OG_PI);
  if (!wanted && !s->active && !(s->weight > 0)) {
    s->weight = s->eased = 0, s->has_side = s->has_full = s->reaching = s->has_body = false;
    s->return_frozen = s->return_owned = false;
    return out;
  }
  if (!tfp_og_frame_ok(upper) || !tfp_og_frame_ok(fore) || !tfp_og_frame_ok(hand) || (target && !tfp_og_frame_ok(target))) {
    out.reason = TFP_OG_NOT_RIGID; /* corrections kept as they were for the next frame; this one is drawn as the body has it */
    return out;
  }
  if (capture) {
    s->return_base[0] = *upper;
    s->return_base[1] = *fore;
    s->return_base[2] = *hand;
    if (!s->return_owned) {
      for (unsigned i = 0; i < 3; ++i) {
        s->written_position[0][i] = upper->values[12 + i] + s->shift[i];
        s->written_position[1][i] = fore->values[12 + i];
        s->written_position[2][i] = hand->values[12 + i];
      }
    }
    s->return_owned = true;
  }
  s->return_frozen = s->freeze_return;
  const TfpOgFrame L[3] = {
      tfp_og_frame(s->return_frozen ? &s->return_base[0] : upper),
      tfp_og_frame(s->return_frozen ? &s->return_base[1] : fore),
      tfp_og_frame(s->return_frozen ? &s->return_base[2] : hand),
  };
  const TfpOgFrame wu = L[0], wf = tfp_og_then(&L[1], &wu), wh = tfp_og_then(&L[2], &wf);
  double S[3], E[3], H[3], es[3], he[3];
  memcpy(S, wu.p, sizeof S), memcpy(E, wf.p, sizeof E), memcpy(H, wh.p, sizeof H);
  tfp_og_sub(E, S, es), tfp_og_sub(H, E, he);
  const double a = tfp_og_len(es), b = tfp_og_len(he);
  if (!(a > 1e-4) || !(b > 1e-4)) { out.reason = TFP_OG_NOT_RIGID; return out; }
  double S0[3]; /* where the arm hangs from: the pose's shoulder, or the caller's anchor (round 70) */
  memcpy(S0, s->has_anchor ? s->anchor : S, sizeof S0);
  if (s->limit_raise_anchor && s->has_anchor && wanted && target) {
    /* The shoulder translation is speed-limited below. Bending the arm
     * from a position it cannot reach yet makes the palm double back. */
    double from[3], step[3];
    if (s->pace_shoulder && s->active) tfp_og_sub(s->written_position[0], S, s->shift);
    for (unsigned i = 0; i < 3; ++i) from[i] = S[i] + s->shift[i];
    tfp_og_sub(S0, from, step);
    const double gap = tfp_og_len(step), available = TFP_OG_SHOULDER_MPS * seconds;
    if (gap > available) {
      for (unsigned i = 0; i < 3; ++i) S0[i] = from[i] + step[i] * (available / gap);
      out.raise_anchor_limited = true;
    }
  }
  /* how far the drive's own joints turned since the last frame (for the log: what the body did, not this) */
  double body = 0;
  for (unsigned j = 0; j < 3; ++j) {
    if (s->has_body) {
      body = fmax(body, tfp_og_angle(L[j].r, s->body[j]));
      if (s->release_with_animation && !wanted && !target && s->has_full && !s->return_owned) {
        /* Move the solved rotation onto this draw's native joint. Its
         * grip correction should fade independently of the magazine path. */
        double correction[3][3];
        tfp_og_rmul_t(s->full[j], s->body[j], correction);
        tfp_og_rmul(correction, L[j].r, s->full[j]);
      }
    }
    memcpy(s->body[j], L[j].r, sizeof s->body[j]);
  }
  s->has_body = true, out.body_degrees = (float)(body * 180 / TFP_OG_PI);
  unsigned reason = TFP_OG_EASING;
  bool usable = target != NULL;
  bool approaching_raise_anchor = false;
  if (!wanted || !target || !s->limit_raise_anchor) s->advancing_raise = false;
  const bool track = wanted && s->track_target && s->pinned && s->reaching && !s->advancing_raise && s->eased >= 1 &&
                     (limit > 0 || (!s->return_frozen && !s->limit_raise_anchor));
  TfpOgFrame T = {0};
  if (usable) {
    T = tfp_og_frame(target);
    double ts[3], th[3];
    tfp_og_sub(T.p, S0, ts), tfp_og_sub(T.p, H, th);
    const double length = a + b, reach = (s->reaching ? TFP_OG_REACH_KEEP : TFP_OG_REACH) * length;
    double span = tfp_og_len(ts);
    /* During a turn the camera and weapon can move apart. Move the planted shoulder just far enough to keep the
     * solve in range, with a bounded allowance beyond the ordinary shoulder motion. Bone lengths stay the same. */
    if (track && s->has_anchor && span > reach && span - reach <= TFP_OG_SHOULDER * length) {
      for (unsigned i = 0; i < 3; ++i) S0[i] += ts[i] * (1 - reach / span);
      span = reach;
    }
    out.reach_share = (float)(span / length);
    if (!(s->reaching && s->pinned) && tfp_og_len(th) > (s->reaching ? TFP_OG_SHIFT_KEEP_M : TFP_OG_SHIFT_M)) usable = false, reason = TFP_OG_TOO_FAR;
    else if (span > reach) {
      /* The shoulder cannot arrive in one draw. If its intended anchor
       * can reach the grip, begin the bounded solve from where it can
       * get this draw. Refusing it would leave the shoulder at rest. */
      if (out.raise_anchor_limited) {
        double from_anchor[3];
        tfp_og_sub(T.p, s->anchor, from_anchor);
        approaching_raise_anchor = tfp_og_len(from_anchor) <= reach;
      }
      if (approaching_raise_anchor) s->advancing_raise = true;
      if (!approaching_raise_anchor) usable = false, reason = TFP_OG_OUT_OF_REACH;
    }
  } else if (wanted) reason = TFP_OG_NO_TARGET;
  const bool going = wanted && usable;
  const bool follow = track && going && !approaching_raise_anchor;
  if (usable) tfp_og_full(s, L, S0, S, E, a, b, &T, TFP_OG_TWIST_DPS * seconds * (TFP_OG_PI / 180), TFP_OG_STRETCH);
  /* the full reach as corrections of the drive's rotations; how far the furthest joint is from the drive's */
  double full_c[3][3][3], most_c = 0;
  if (s->has_full)
    for (unsigned j = 0; j < 3; ++j) {
      tfp_og_rmul_t(s->full[j], L[j].r, full_c[j]);
      double id[3][3];
      tfp_og_identity(id);
      most_c = fmax(most_c, tfp_og_angle(full_c[j], id));
    }
  /* the ease: a smoothstep over EASE_S at the quickest, slowed so that it turns no joint by more than BUDGET of the
   * frame's allowance (a long reach eases over more frames, not in bigger steps) */
  if (seconds > 0) {
    double raw = going && s->has_full ? fmin(1, s->weight + seconds / TFP_OG_EASE_S) : fmax(0, s->weight - seconds / TFP_OG_EASE_S);
    double eased = raw * raw * (3 - 2 * raw);
    if (most_c > 1e-9) {
      const double most = TFP_OG_EASE_BUDGET * limit / most_c;
      if (fabs(eased - s->eased) > most) {
        eased = s->eased + (eased > s->eased ? most : -most);
        raw = eased >= 1 ? 1 : eased <= 0 ? 0 : .5 - sin(asin(1 - 2 * eased) / 3); /* the smoothstep's inverse */
      }
    }
    s->weight = raw, s->eased = eased;
  }
  const double w = s->has_full ? s->eased : 0;
  /* the corrections wanted (a share of the full reach, the shorter way), and the shoulder's move */
  double want[3][3][3], want_shift[3];
  for (unsigned j = 0; j < 3; ++j) {
    if (w >= 1) memcpy(want[j], full_c[j], sizeof want[j]);
    else if (w > 0) tfp_og_part(full_c[j], w, want[j]);
    else tfp_og_identity(want[j]);
  }
  for (unsigned i = 0; i < 3; ++i) want_shift[i] = w > 0 ? s->full_shift[i] * w : 0;
  /* each written joint from the last frame's by at most `limit`: what is drawn turns no faster, whatever the drive's own
   * pose did (a correction that only undoes the body's swing is not limited) */
  double most = 0, next[3][3][3];
  bool any = false, cut = false;
  double joint_limit[3] = {limit, limit, limit};
  if (s->share_reach_progress && going && s->active && limit > 0 && !follow) {
    /* Limit the reach by the joint that needs the most rotation. Pacing
     * each joint separately can make the wrist reverse near the grip. */
    double angle[3], widest = 0;
    for (unsigned j = 0; j < 3; ++j) {
      double to[3][3];
      tfp_og_rmul(want[j], L[j].r, to);
      angle[j] = tfp_og_angle(s->o[j], to);
      widest = fmax(widest, angle[j]);
    }
    if (widest > limit)
      for (unsigned j = 0; j < 3; ++j) joint_limit[j] = angle[j] * (limit / widest);
  }
  for (unsigned j = 0; j < 3; ++j) {
    if (!(limit > 0) && !follow) { /* no time: the corrections stay */
      if (s->return_owned && s->active) {
        memcpy(next[j], s->o[j], sizeof next[j]);
        tfp_og_rmul_t(next[j], L[j].r, s->c[j]);
      } else tfp_og_rmul(s->c[j], L[j].r, next[j]);
    } else {
      double from[3][3], to[3][3];
      bool held;
      if (s->active && s->release_with_animation && !wanted && !s->return_owned)
        tfp_og_rmul(s->c[j], L[j].r, from);
      else if (s->active) memcpy(from, s->o[j], sizeof from);
      else memcpy(from, L[j].r, sizeof from);
      tfp_og_rmul(want[j], L[j].r, to);
      const double moved = tfp_og_towards(from, to, follow ? TFP_OG_PI : joint_limit[j], next[j], &held);
      if (held) tfp_og_rmul_t(next[j], L[j].r, s->c[j]), cut = true;
      else memcpy(s->c[j], want[j], sizeof want[j]);
      if (moved > most) most = moved;
    }
    if (!tfp_og_is_identity(s->c[j])) any = true;
  }
  /* On a reload handoff, measure the step from the actual written shoulder.
   * A correction relative to last frame's source would jump if that source changed. */
  if (s->return_owned)
    tfp_og_sub(s->written_position[0], S, s->shift);
  if (limit > 0 || follow) {
    double d[3];
    tfp_og_sub(want_shift, s->shift, d);
    const double gap = tfp_og_len(d);
    double speed = TFP_OG_SHOULDER_MPS;
    /* As the native wrist settles, accelerate from the ordinary shoulder
     * speed over half the grip blend. Brake over the same time scale as
     * the shoulder nears the requested position. */
    if (s->native_carry_return && going && !follow && w > .5 && gap > speed * seconds) {
      const double ramp_s = .5 * TFP_OG_EASE_S;
      const double share = fmin(1, (s->shoulder_return_s + .5 * seconds) / ramp_s);
      /* Introduce shoulder travel during the second half of the return.
       * Spread the same reach over more draws while the wrist settles. */
      const double blend = (w - .5) * 2;
      speed = fmin(speed + .5 * (TFP_OG_RELEASE_MPS - speed) * blend * share, fmax(speed, gap / ramp_s));
      s->shoulder_return_s = fmin(ramp_s, s->shoulder_return_s + seconds);
    } else s->shoulder_return_s = 0;
    const double may = speed * seconds;
    if (!follow && gap > may) {
      out.shoulder_limited = true;
      for (unsigned i = 0; i < 3; ++i) s->shift[i] += d[i] * (may / gap);
      cut = true;
    } else memcpy(s->shift, want_shift, sizeof want_shift);
  }
  double position[3][3];
  for (unsigned j = 0; j < 3; ++j) memcpy(position[j], L[j].p, sizeof position[j]);
  for (unsigned i = 0; i < 3; ++i) position[0][i] += s->shift[i];
  const bool handoff = s->return_owned && s->active && !s->return_frozen && !follow;
  if (s->return_frozen && s->active && !follow && seconds > 0 &&
      tfp_og_bound_captured_step(s, next, position, TFP_OG_RELEASE_MPS * seconds, &most)) {
    for (unsigned j = 0; j < 3; ++j) tfp_og_rmul_t(next[j], L[j].r, s->c[j]);
    tfp_og_sub(position[0], S, s->shift);
    out.endpoint_limited = true;
    cut = any = true;
  } else if (handoff) {
    /* Bound the combined elbow and wrist travel. The individual joint
     * limits permit a large endpoint step when both bones turn together. */
    double delta[3][3], angle[3], travel = 0;
    for (unsigned j = 0; j < 3; ++j) {
      tfp_og_sub(position[j], s->written_position[j], delta[j]);
      travel += tfp_og_len(delta[j]);
      angle[j] = tfp_og_angle(s->o[j], next[j]);
    }
    const double upper_len = fmax(a, tfp_og_len(s->written_position[1]));
    const double fore_len = fmax(b, tfp_og_len(s->written_position[2]));
    travel += upper_len * angle[0] + fore_len * (angle[0] + angle[1]);
    const double step = TFP_OG_RELEASE_MPS * seconds;
    if (travel > step) {
      out.endpoint_limited = true;
      const double fraction = step / travel;
      most = 0;
      for (unsigned j = 0; j < 3; ++j) {
        double limited[3][3];
        bool held;
        most = fmax(most, tfp_og_towards(s->o[j], next[j], angle[j] * fraction, limited, &held));
        memcpy(next[j], limited, sizeof limited);
        tfp_og_rmul_t(next[j], L[j].r, s->c[j]);
        for (unsigned i = 0; i < 3; ++i)
          position[j][i] = s->written_position[j][i] + fraction * delta[j][i];
      }
      tfp_og_sub(position[0], S, s->shift);
      cut = any = true;
    }
  }
  if (s->return_owned) memcpy(s->written_position, position, sizeof position);
  else memcpy(s->written_position[0], position[0], sizeof position[0]);
  if (follow) out.limit_degrees = 180;
  if (!going || (!approaching_raise_anchor && s->weight >= 1 && !cut)) s->advancing_raise = false;
  if (s->shift[0] != 0 || s->shift[1] != 0 || s->shift[2] != 0) any = true;
  out.step_degrees = (float)(most * 180 / TFP_OG_PI), out.weight = (float)w, out.cut = cut;
  s->active = any || s->return_frozen;
  s->return_owned = s->return_frozen || (s->return_owned && !follow && any);
  if (!s->active) {
    if (!(s->weight > 0)) s->has_side = s->has_full = false;
    s->reaching = going && !approaching_raise_anchor;
    out.reason = going ? TFP_OG_EASING : reason == TFP_OG_EASING ? TFP_OG_IDLE : reason;
    return out;
  }
  /* the written locals: the rotations limited above, the drive's positions, the upper arm's moved with the shoulder */
  TfpGraftMatrix *const m[3] = {upper, fore, hand};
  TfpOgFrame now[3];
  for (unsigned j = 0; j < 3; ++j) {
    now[j] = L[j];
    memcpy(now[j].r, next[j], sizeof next[j]);
    memcpy(s->o[j], next[j], sizeof next[j]);
    for (unsigned i = 0; i < 3; ++i)
      for (unsigned k = 0; k < 3; ++k) m[j]->values[4 * i + k] = (float)now[j].r[i][k];
    memcpy(now[j].p, position[j], sizeof position[j]);
    if (j == 0 || s->return_frozen || handoff)
      for (unsigned i = 0; i < 3; ++i) m[j]->values[12 + i] = (float)now[j].p[i];
  }
  out.shoulder_m = (float)tfp_og_len(s->shift);
  const TfpOgFrame nf = tfp_og_then(&now[1], &now[0]), nh = tfp_og_then(&now[2], &nf);
  double d[3];
  tfp_og_sub(nh.p, H, d), out.shift_m = (float)tfp_og_len(d);
  if (target) tfp_og_sub(nh.p, T.p, d), out.to_target_m = (float)tfp_og_len(d);
  s->reaching = going && !approaching_raise_anchor;
  out.reason = going ? (s->reaching && s->weight >= 1 && !cut ? TFP_OG_HELD : TFP_OG_EASING) : reason;
  return out;
}
#endif
