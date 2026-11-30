#ifndef TFP_CAMERA_UPHILL_H
#define TFP_CAMERA_UPHILL_H
#include "camera_traversal.h"
#include "camera_math.h"

typedef struct TfpUphillVault {
  double tick, previous_ms, vault_at, release_at, prime_at, correction_at;
  float root[3], root_step[3], wanted[3], base[3], base_step[3];
  float low_z, offset, speed;
  bool known, holding, released, primed, catch_up, pursuing, started;
} TfpUphillVault;

static inline void tfp_uphill_reset(TfpUphillVault *s) {
  memset(s, 0, sizeof *s);
}

static inline void tfp_uphill_interrupt(TfpUphillVault *s) {
  s->holding = s->released = s->primed = s->catch_up = s->pursuing = false;
}

/* Only follow a late, predominantly vertical eye catch-up after a sustained low vault.
 * Keep the additive correction separate from the baseline continuity history. */
static inline float tfp_uphill_step(TfpUphillVault *s, bool hip, uint32_t mask, const float root[3],
                                    const float wanted[3], const float base[3], double tick, uint32_t max_gap_ms) {
  s->started = false;
  if (!isfinite(tick) || !tfp_finite3(root) || !tfp_finite3(wanted) || !tfp_finite3(base)) {
    tfp_uphill_reset(s);
    return 0;
  }
  if (s->known && (tick < s->tick || tick-s->tick > max_gap_ms)) tfp_uphill_reset(s);
  const double ms = s->known ? tick-s->tick : 0;
  if (!hip || (mask != 0 && mask != TFP_TRAVERSAL_BIT)) tfp_uphill_interrupt(s);
  if (s->known && ms < 4) {
    if (mask != 0) s->pursuing = false;
    return s->offset; /* Another setter on the same presentation tick. */
  }

  const bool sampled = s->known && ms <= 90;
  const bool consecutive = sampled && s->previous_ms >= 4 && s->previous_ms <= 90;
  const float dt = (float)(ms/1000);
  const float root_dz = root[2]-s->root[2], eye_dz = wanted[2]-s->wanted[2];
  bool prime = false;
  if (!sampled) tfp_uphill_interrupt(s);
  if (hip && mask == TFP_TRAVERSAL_BIT) {
    s->released = s->pursuing = false;
    if (!s->holding) {
      s->vault_at = tick;
      s->low_z = sampled ? fminf(s->root[2], root[2]) : root[2];
      s->primed = s->catch_up = false;
    }
    s->low_z = fminf(s->low_z, root[2]);
    s->holding = true;
  } else if (hip && mask == 0) {
    if (s->holding) {
      s->released = s->tick-s->vault_at >= TFP_VAULT_MIN_DURATION_MS && s->root[2]-s->low_z >= TFP_VAULT_MIN_RISE_M;
      s->release_at = s->tick;
      s->holding = false;
    }
    const double since_release = tick-s->release_at;
    if (!consecutive || since_release > 220 || root_dz < -.9f*dt) s->released = false;
    if (s->released && root_dz >= .9f*dt
        && hypotf(wanted[0]-s->wanted[0]-s->root_step[0], wanted[1]-s->wanted[1]-s->root_step[1]) <= .12f*dt) {
      const float previous_dt = (float)(s->previous_ms/1000);
      if (s->root_step[2] >= .9f*previous_dt && eye_dz-s->root_step[2] >= 1.3f*dt) {
        s->correction_at = tick;
        s->catch_up = s->primed && tick-s->prime_at <= 90;
        s->started = s->pursuing = true;
        s->released = false;
      } else if (!s->primed && s->offset == 0 && s->speed == 0 && since_release >= 60 && since_release <= 170
          && s->root_step[2] >= -.12f*previous_dt
          && eye_dz >= .25f*dt && eye_dz <= root_dz+.4f*dt) {
        /* The root and eye have started up together. Lead by a small amount once;
         * further anticipation requires the native eye catch-up above. */
        s->prime_at = tick;
        s->primed = prime = true;
      }
    }
  }

  float base_step[3];
  for (unsigned i = 0; i < 3; ++i) base_step[i] = base[i]-s->base[i];
  if (prime || s->pursuing || s->offset != 0 || s->speed != 0) {
    const float carried_dt = fminf(dt, .09f);
    const float age = (float)((tick-s->correction_at)/1000);
    const bool catch_up = s->pursuing && s->catch_up && age <= .145f;
    const bool lead = prime || catch_up;
    const float acceleration = lead ? 90.0f : 20.0f;
    const float max_speed = lead ? 2.65f : 1.6f;
    const float weight = s->pursuing ? fminf(1, fmaxf(0, 1-(age-.4f)/.35f)) : 0;
    const float anticipated = catch_up ? .052f*fminf(5, fmaxf(0, (root_dz-eye_dz)/dt)) : 0;
    const float goal = prime ? .032f : (catch_up ? .65f : .5f)*weight*(wanted[2]-base[2])+anticipated;
    const float error = goal-s->offset;
    const float speed = copysignf(fminf(max_speed, fminf(sqrtf(2*fabsf(error)*acceleration), fabsf(error)/(lead ? .040f : .05f))), error);
    float dv = fminf(acceleration*carried_dt, fmaxf(-acceleration*carried_dt, speed-s->speed));
    if (consecutive) {
      float impulse[3];
      for (unsigned i = 0; i < 3; ++i) impulse[i] = base_step[i]-s->base_step[i]*(float)(ms/s->previous_ms);
      const float xy2 = impulse[0]*impulse[0]+impulse[1]*impulse[1];
      const float cap = fmaxf(.035f, sqrtf(xy2+impulse[2]*impulse[2])+.00075f);
      const float z_limit = sqrtf(fmaxf(0, cap*cap-xy2));
      /* During catch-up, bound the positive vertical step change of the presented
       * eye. On the unconfirmed frame, avoid forcing a downward adjustment. */
      float z_high = z_limit;
      if (lead) z_high = fminf(.10f, fmaxf(.025f, 49*dt*dt));
      if (prime) z_high = fmaxf(z_high, impulse[2]);
      const float z_low = lead ? fmaxf(z_limit, 30*dt*dt) : z_limit;
      dv = fminf((z_high-impulse[2])/dt, fmaxf((-z_low-impulse[2])/dt, dv));
    }
    if (lead) dv = fminf(max_speed-s->speed, fmaxf(-3.2f-s->speed, dv));
    if (prime) dv = fminf(dv, .018f/dt);
    s->speed += dv;
    s->offset += s->speed*carried_dt;
    if (weight == 0) {
      s->pursuing = false;
      if (fabsf(s->offset) < .00001f && fabsf(s->speed) < .002f) s->offset = s->speed = 0;
    }
  }
  for (unsigned i = 0; i < 3; ++i) {
    s->root_step[i] = root[i]-s->root[i];
    s->base_step[i] = base_step[i];
  }
  memcpy(s->root, root, sizeof s->root);
  memcpy(s->wanted, wanted, sizeof s->wanted);
  memcpy(s->base, base, sizeof s->base);
  s->known = true;
  s->tick = tick;
  s->previous_ms = ms;
  return s->offset;
}
#endif
