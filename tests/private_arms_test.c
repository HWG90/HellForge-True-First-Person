/* Round 82: the private arms (src/private_arms.h). A private, unparented unit of the first-person rig's own resource is posed
 * so that its world matrices are the rig's: each node's local record is the rig's world matrix in its parent's (from the
 * private unit's own link words: mode 1, the parent in the high half), a root its world matrix as it is; the record's
 * last 16 bytes (scale and one word) stay the private unit's own; a record already as wanted is not written. And when the
 * tick spawns, keeps or destroys the unit, which of its meshes are hidden, and the readback's gap.
 *
 *   private_arms_test */
#include "private_arms.h"
#include <stdio.h>
#include <stdlib.h>

static unsigned checks;
#define CHECK(x) do { checks++; if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

/* A rigid matrix: a turn of `degrees` about Z, then about X by half of it, at p. */
static TfpGraftMatrix rigid(float degrees, float x, float y, float z) {
  const float a = degrees * 0.017453293f, b = a / 2;
  const float ca = cosf(a), sa = sinf(a), cb = cosf(b), sb = sinf(b);
  /* rows: Rz then Rx (row vectors: v * Rz * Rx) */
  TfpGraftMatrix rz = {.values = {ca, sa, 0, 0, -sa, ca, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
  TfpGraftMatrix rx = {.values = {1, 0, 0, 0, 0, cb, sb, 0, 0, -sb, cb, 0, x, y, z, 1}};
  return tfp_graft_product(&rz, &rx);
}
/* What the engine makes of a unit's records (row vectors: world = local * parent's world), the scale words ignored. */
static void evaluate(const TfpGraftLocal *locals, const uint32_t *links, unsigned n, TfpGraftMatrix *worlds) {
  for (unsigned i = 0; i < n; ++i) {
    TfpGraftMatrix local = tfp_graft_local_matrix(&locals[i]);
    const unsigned parent = links[i] >> 16;
    worlds[i] = (links[i] & 0xffff) == 1 && parent < i ? tfp_graft_product(&local, &worlds[parent]) : local;
  }
}

static void copies_the_worlds(void) {
  enum { N = 8 };
  /* 0 root; 1 under 0; 2 under 1; 3 under 1; 4 a second root (mode 0); 5 under 4; 6 linked elsewhere (mode 2: a root here);
   * 7 under 6 */
  const uint32_t links[N] = {0, (0u << 16) | 1, (1u << 16) | 1, (1u << 16) | 1, 0, (4u << 16) | 1, (3u << 16) | 2, (6u << 16) | 1};
  TfpGraftMatrix rig[N];
  for (unsigned i = 0; i < N; ++i) rig[i] = rigid(10.0f * (float)i + 3, .1f * (float)i, -.2f + .05f * (float)i, 1.5f + .01f * (float)i);
  TfpGraftLocal own[N], out[N];
  bool changed[N];
  for (unsigned i = 0; i < N; ++i) {
    memset(&own[i], 0, sizeof own[i]);
    own[i].basis[0] = own[i].basis[4] = own[i].basis[8] = 1;
    own[i].preserved[0] = own[i].preserved[1] = own[i].preserved[2] = 1, own[i].preserved[3] = 7; /* the private unit's own words */
  }
  CHECK(tfp_private_arms_locals(rig, links, N, own, out, changed) == N);
  for (unsigned i = 0; i < N; ++i) CHECK(changed[i] && !memcmp(out[i].preserved, own[i].preserved, sizeof own[i].preserved));
  TfpGraftMatrix got[N];
  evaluate(out, links, N, got);
  float degrees = 0;
  const float off = tfp_private_arms_gap(got, rig, N, &degrees);
  fprintf(stderr, "copy: %.9f m, %.6f degrees\n", (double)off, (double)degrees);
  CHECK(off < 1e-5f && degrees < .005f);
  /* the same again from what was written: nothing to write */
  CHECK(tfp_private_arms_locals(rig, links, N, out, own, changed) == 0);
  for (unsigned i = 0; i < N; ++i) CHECK(!changed[i] && !memcmp(&own[i], &out[i], sizeof own[i]));
  /* one node of the rig moves: that node alone, its children's locals unchanged */
  rig[2] = rigid(50, .3f, .1f, 1.2f);
  CHECK(tfp_private_arms_locals(rig, links, N, own, out, changed) == 1 && changed[2]);
  /* the root moves and nothing else in the world: every direct child's local changes (their worlds stayed) */
  memcpy(own, out, sizeof own);
  rig[0] = rigid(1, 5, 5, 5);
  CHECK(tfp_private_arms_locals(rig, links, N, own, out, changed) == 2 && changed[0] && changed[1]);
}
static void refuses_what_it_cannot_copy(void) {
  enum { N = 3 };
  const uint32_t links[N] = {0, 1, (1u << 16) | 1};
  TfpGraftMatrix rig[N] = {rigid(0, 0, 0, 0), rigid(10, 1, 0, 0), rigid(20, 1, 1, 0)};
  TfpGraftLocal own[N] = {{.basis = {1, 0, 0, 0, 1, 0, 0, 0, 1}}}, out[N];
  own[1] = own[2] = own[0];
  bool changed[N];
  /* a parent at or after its child (a table that is not this rig's): refused, nothing written */
  const uint32_t bad[N] = {0, (2u << 16) | 1, (1u << 16) | 1};
  CHECK(tfp_private_arms_locals(rig, bad, N, own, out, changed) == -1);
  /* a matrix that is not rigid: refused */
  rig[1].values[0] = 3;
  CHECK(tfp_private_arms_locals(rig, links, N, own, out, changed) == -1);
  rig[1] = rigid(10, 1, 0, 0);
  rig[2].values[13] = NAN;
  CHECK(tfp_private_arms_locals(rig, links, N, own, out, changed) == -1);
  CHECK(tfp_private_arms_locals(rig, links, 0, own, out, changed) == -1);
  CHECK(tfp_private_arms_locals(rig, links, TFP_PRIVATE_ARMS_MAX_NODES + 1, own, out, changed) == -1);
}
static void gap(void) {
  TfpGraftMatrix a[2] = {rigid(0, 0, 0, 0), rigid(0, 1, 0, 0)}, b[2] = {rigid(0, 0, 0, 0), rigid(0, 1, .003f, 0)};
  float degrees = -1;
  CHECK(fabsf(tfp_private_arms_gap(a, b, 2, &degrees) - .003f) < 1e-6f && degrees == 0);
  b[0] = rigid(2, 0, 0, 0);
  CHECK(tfp_private_arms_gap(a, b, 2, &degrees) > .002f && fabsf(degrees - 2.2f) < .2f); /* 2 about Z and 1 about X */
}
static void lifecycle(void) {
  /* want: the file says on, the view is the native first person and the rig is known */
  CHECK(tfp_private_arms_step(true, true, false, false) == TFP_PRIVATE_ARMS_SPAWN);
  CHECK(tfp_private_arms_step(true, true, true, true) == TFP_PRIVATE_ARMS_KEEP);
  CHECK(tfp_private_arms_step(true, true, true, false) == TFP_PRIVATE_ARMS_SPAWN);   /* it died (a new world): spawned again */
  CHECK(tfp_private_arms_step(false, true, true, true) == TFP_PRIVATE_ARMS_DESTROY); /* the file gone or off */
  CHECK(tfp_private_arms_step(false, false, true, false) == TFP_PRIVATE_ARMS_FORGET); /* nothing alive to destroy */
  CHECK(tfp_private_arms_step(false, false, false, false) == TFP_PRIVATE_ARMS_KEEP);
  /* no rig to follow (another camera, no player): kept but not shown, never spawned for it */
  CHECK(tfp_private_arms_step(true, false, false, false) == TFP_PRIVATE_ARMS_KEEP);
  CHECK(tfp_private_arms_step(true, false, true, true) == TFP_PRIVATE_ARMS_KEEP);
  /* shown only in the native first-person view with the rig followed this frame */
  CHECK(tfp_private_arms_shown(true, false, true, true) && !tfp_private_arms_shown(true, false, false, true) && !tfp_private_arms_shown(false, false, true, true) &&
        !tfp_private_arms_shown(true, false, true, false));
  /* round 82 session 1: a swap's head camera or a sprint (another camera kind) while the view holds its lease or a hold: shown */
  CHECK(tfp_private_arms_shown(false, true, true, true) && !tfp_private_arms_shown(false, true, false, true) && !tfp_private_arms_shown(false, true, true, false));
  /* the private unit's meshes: the two shoulder pads hidden (round 80's armour shoulders stay the body's question) */
  CHECK(tfp_private_arms_hide_mesh(TFP_PRIVATE_ARMS_PAD_L) && tfp_private_arms_hide_mesh(TFP_PRIVATE_ARMS_PAD_R) && !tfp_private_arms_hide_mesh(0x12345678));
}
static void words(void) {
  CHECK(tfp_private_arms_word("") == 0 && tfp_private_arms_word("off\n") == 0 && tfp_private_arms_word("on") == 1 && tfp_private_arms_word("x") == 1);
  CHECK(tfp_private_arms_word(NULL) == 0);
}

/* Merge of rounds 81 and 82 (tfp_private_arms_skin_plan): the private arms, while shown, replace the early refill for the arms
 * they draw; otherwise round 81's refill is unchanged, and round 82's count-only records only without the reach's meshes. */
static void skin_plan(void) {
  TfpPrivateSkinPlan p;
  /* private arms off (round 81 alone): the reach's meshes with the early refill as it is (on with Animated arms off, off with it on) */
  p = tfp_private_arms_skin_plan(true, true, false, false, false);
  CHECK(p.meshes == TFP_PRIVATE_SKIN_REACH && p.early && p.patch);
  p = tfp_private_arms_skin_plan(true, false, false, false, false);
  CHECK(p.meshes == TFP_PRIVATE_SKIN_REACH && !p.early && p.patch);
  p = tfp_private_arms_skin_plan(false, false, false, false, false); /* Animated arms on: no meshes, the hook only forwards */
  CHECK(p.meshes == TFP_PRIVATE_SKIN_NONE && !p.early);
  /* both on, the private arms shown: they replace the refill (the game's rig is hidden); their own messages counted only */
  p = tfp_private_arms_skin_plan(true, true, true, true, true);
  CHECK(p.meshes == TFP_PRIVATE_SKIN_PRIVATE && !p.early && !p.patch);
  p = tfp_private_arms_skin_plan(false, false, true, true, true);
  CHECK(p.meshes == TFP_PRIVATE_SKIN_PRIVATE && !p.early && !p.patch);
  /* both on, the private arms spawned but not shown (the gate let go: the game's rig drawn): round 81's refill of the game's rig */
  p = tfp_private_arms_skin_plan(true, true, true, false, true);
  CHECK(p.meshes == TFP_PRIVATE_SKIN_REACH && p.early && p.patch);
  /* shown but its world array not readable (dead this frame): never the private unit's, round 81 as without it */
  p = tfp_private_arms_skin_plan(true, true, true, true, false);
  CHECK(p.meshes == TFP_PRIVATE_SKIN_REACH && p.early && p.patch);
  /* round 82 as merged on main: no reach meshes wanted, a spawned unit's messages counted, never refilled */
  p = tfp_private_arms_skin_plan(false, false, true, false, true);
  CHECK(p.meshes == TFP_PRIVATE_SKIN_PRIVATE && !p.early && !p.patch);
  p = tfp_private_arms_skin_plan(false, true, true, false, false);
  CHECK(p.meshes == TFP_PRIVATE_SKIN_NONE);
  /* the early refill never runs on the private unit's meshes, whatever the inputs */
  for (unsigned m = 0; m < 32; ++m) {
    p = tfp_private_arms_skin_plan(m & 1, m & 2, m & 4, m & 8, m & 16);
    CHECK(p.meshes != TFP_PRIVATE_SKIN_PRIVATE || (!p.early && !p.patch));
    CHECK(!p.early || (m & 2));                  /* never switched on by the private arms */
    CHECK(p.meshes != TFP_PRIVATE_SKIN_REACH || (m & 1));
  }
}

int main(void) {
  copies_the_worlds();
  refuses_what_it_cannot_copy();
  gap();
  lifecycle();
  words();
  skin_plan();
  printf("private_arms_test: %u checks\n", checks);
  return 0;
}
