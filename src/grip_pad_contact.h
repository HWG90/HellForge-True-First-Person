/* Standard Vertical Grip contact envelope in IK_left coordinates. The signed
 * offsets describe sixteen supporting planes per height slice, in 0.01 mm.
 * The landmarks on the last two phalanges approximate the outside of a glove. */
#ifndef TFP_GRIP_PAD_CONTACT_H
#define TFP_GRIP_PAD_CONTACT_H
#include "arm_graft.h"
#include <stdint.h>
#include <math.h>
static const int16_t tfp_pad_sections[][16] = {
  {6055, 2952, -600, -4062, -6900, -8675, -9129, -8193, -6010, -2912, 636, 4091, 6923, 8701, 9164, 8237},
  {9940, 7371, 3882, 324, -2659, -4635, -5646, -5479, -4309, -2483, 665, 4127, 6961, 9037, 10555, 10996},
  {9937, 7354, 4594, 1551, -1729, -4439, -5670, -5490, -4306, -2465, 679, 4128, 6969, 9071, 10580, 11007},
  {9862, 7319, 4565, 1515, -1766, -4472, -5694, -5613, -4371, -2464, 648, 4026, 6995, 9092, 10604, 10909},
  {9750, 7275, 4472, 1332, -1818, -4505, -5741, -5663, -4487, -2476, 548, 3858, 6917, 8995, 10567, 10879},
  {9490, 7089, 4321, 1117, -1944, -4644, -5934, -5833, -4780, -2658, 337, 3619, 6636, 8725, 10330, 10656},
  {9188, 6862, 4010, 795, -2323, -5007, -6338, -6234, -5099, -2867, 126, 3319, 6320, 8442, 10010, 10315},
  {8951, 6664, 3717, 347, -2788, -5416, -6733, -6665, -5290, -3016, 12, 3212, 6019, 8369, 9700, 9918},
  {8832, 6515, 3561, 176, -3139, -5515, -6834, -6850, -5400, -3127, -84, 3145, 6022, 8393, 9706, 9803},
  {8713, 6367, 3404, 34, -3178, -5551, -6858, -6898, -5510, -3238, -180, 3078, 6061, 8426, 9731, 9776},
  {8593, 6230, 3248, -107, -3214, -5585, -6881, -6905, -5620, -3336, -254, 3046, 6107, 8463, 9756, 9792},
  {8607, 6227, 3191, -135, -3228, -5655, -6887, -6866, -5581, -3253, -168, 3147, 6204, 8477, 9813, 9861},
  {8662, 6286, 3224, -108, -3204, -5658, -6867, -6813, -5524, -3171, -83, 3247, 6306, 8542, 9880, 9936},
  {8716, 6344, 3256, -82, -3179, -5661, -6847, -6762, -5472, -3100, -9, 3331, 6389, 8594, 9940, 10005},
  {8743, 6361, 3264, -80, -3181, -5682, -6856, -6744, -5439, -3053, 50, 3397, 6454, 8634, 9978, 10047},
  {8769, 6374, 3264, -86, -3193, -5709, -6866, -6725, -5405, -3005, 110, 3463, 6518, 8674, 10016, 10088},
  {8796, 6386, 3265, -92, -3204, -5736, -6876, -6706, -5372, -2957, 169, 3530, 6582, 8714, 10055, 10129},
  {8814, 6393, 3262, -101, -3218, -5763, -6889, -6695, -5349, -2922, 214, 3580, 6632, 8751, 10088, 10160},
  {8826, 6390, 3248, -123, -3243, -5794, -6906, -6692, -5331, -2890, 257, 3631, 6683, 8788, 10119, 10186},
  {8837, 6387, 3234, -144, -3267, -5824, -6923, -6688, -5313, -2858, 301, 3682, 6734, 8824, 10150, 10212},
  {8848, 6384, 3219, -165, -3292, -5854, -6940, -6685, -5300, -2835, 332, 3718, 6771, 8858, 10178, 10233},
  {8830, 6356, 3183, -207, -3334, -5889, -6971, -6711, -5311, -2832, 346, 3739, 6796, 8888, 10195, 10229},
  {8812, 6324, 3139, -258, -3385, -5925, -7002, -6737, -5322, -2830, 360, 3761, 6820, 8918, 10212, 10226},
  {8794, 6291, 3096, -308, -3436, -5962, -7033, -6763, -5334, -2827, 375, 3782, 6845, 8948, 10229, 10222},
  {8768, 6254, 3048, -362, -3489, -5999, -7068, -6797, -5355, -2836, 375, 3788, 6857, 8975, 10241, 10209},
  {8734, 6206, 2989, -429, -3553, -6039, -7106, -6838, -5382, -2849, 374, 3794, 6868, 9002, 10251, 10190},
  {8701, 6158, 2929, -495, -3617, -6079, -7144, -6880, -5408, -2861, 373, 3800, 6879, 9029, 10261, 10171},
  {8667, 6110, 2870, -561, -3681, -6119, -7183, -6921, -5438, -2880, 363, 3797, 6882, 9054, 10268, 10149},
  {8612, 6043, 2794, -644, -3759, -6163, -7231, -6985, -5487, -2915, 340, 3781, 6874, 9076, 10267, 10108},
  {8556, 5973, 2712, -733, -3844, -6208, -7279, -7049, -5536, -2949, 317, 3765, 6865, 9155, 10264, 10067},
  {8500, 5903, 2629, -822, -3930, -6215, -7341, -7112, -5585, -2984, 294, 3749, 6853, 9136, 10247, 10026},
  {8469, 5852, 2562, -900, -4007, -6286, -7390, -7150, -5600, -2979, 316, 3773, 6803, 8798, 10140, 10018},
  {8466, 5834, 2533, -942, -4127, -6683, -7651, -7189, -5597, -2961, 328, 3778, 6818, 8826, 10049, 10001},
  {7418, 5196, 2183, -1156, -4296, -6750, -8166, -8334, -7234, -5032, -2064, 1218, 4331, 6840, 8308, 8511}
};
static const double tfp_pad_normals[][2] = {
  {1.000000000, 0.000000000},
  {0.923879533, 0.382683432},
  {0.707106781, 0.707106781},
  {0.382683432, 0.923879533},
  {0.000000000, 1.000000000},
  {-0.382683432, 0.923879533},
  {-0.707106781, 0.707106781},
  {-0.923879533, 0.382683432},
  {-1.000000000, 0.000000000},
  {-0.923879533, -0.382683432},
  {-0.707106781, -0.707106781},
  {-0.382683432, -0.923879533},
  {-0.000000000, -1.000000000},
  {0.382683432, -0.923879533},
  {0.707106781, -0.707106781},
  {0.923879533, -0.382683432}
};
typedef struct TfpPadProbe { unsigned joint; int16_t point[3]; } TfpPadProbe;
static const TfpPadProbe tfp_pad_probes[][12] = {
  {{1, {94, 635, -1106}}, {1, {1204, 745, -725}}, {1, {-279, 1047, -1095}}, {1, {-186, 567, -1559}}, {1, {898, 517, -966}}, {1, {538, 977, -610}}, {2, {-230, 517, -998}}, {2, {799, 252, -679}}, {2, {-65, 778, -560}}, {2, {-755, 715, -1046}}, {2, {254, 331, -986}}, {2, {-365, 408, -1457}}},
  {{1, {1651, 237, -897}}, {1, {1243, -320, -1134}}, {1, {1378, 54, -985}}, {1, {1688, 477, -897}}, {1, {1529, 110, -888}}, {1, {1492, 464, -840}}, {2, {22, 404, -1088}}, {2, {1778, 517, -667}}, {2, {-617, 531, -1525}}, {2, {933, 738, -625}}, {2, {982, 236, -951}}, {2, {-321, 145, -1648}}},
  {{1, {1839, -412, -1243}}, {2, {1638, -83, -888}}, {2, {-405, 157, -1791}}, {2, {2410, 279, -635}}, {2, {-108, -363, -1464}}, {2, {2310, -454, -646}}, {2, {852, -16, -905}}},
  {{2, {2081, -470, -950}}, {2, {-90, -492, -1375}}, {2, {658, -797, -704}}, {2, {1111, -548, -1148}}, {2, {1660, -205, -1241}}, {2, {1570, -772, -807}}}
};
static const unsigned tfp_pad_counts[] = {12, 12, 7, 6};

static inline double tfp_pad_distance(double x, double y, double z) {
  const double bottom = -73.152, top = 58.181;
  const double position = (y - bottom) * 33 / (top - bottom);
  const unsigned index = (unsigned)fmax(0, fmin(32, floor(position)));
  const double part = fmax(0, fmin(1, position - index));
  double distance = fmax(bottom - y, y - top);
  for (unsigned i = 0; i < 16; ++i) {
    const double a = tfp_pad_sections[index][i], b = tfp_pad_sections[index + 1][i];
    const double plane = x*tfp_pad_normals[i][0] + z*tfp_pad_normals[i][1] - .01*(a + part*(b-a));
    if (plane > distance) distance = plane;
  }
  return distance;
}

/* Rotate about each phalanx's local Y. Its origin and length stay fixed. */
static inline void tfp_pad_open_joint(TfpGraftMatrix *m, double cosine, double sine) {
  for (unsigned axis = 0; axis < 3; ++axis) {
    const float x = m->values[axis], z = m->values[8+axis];
    m->values[axis] = (float)(cosine*x - sine*z);
    m->values[8+axis] = (float)(sine*x + cosine*z);
  }
}
static inline double tfp_pad_clearance(unsigned digit, const TfpGraftMatrix local[3],
                                       const TfpGraftMatrix *wrist, double degrees) {
  TfpGraftMatrix joints[3];
  const double radians = degrees * .017453292519943295;
  const double cosine = cos(radians), sine = sin(radians);
  for (unsigned i = 0; i < 3; ++i) {
    TfpGraftMatrix m = local[i];
    tfp_pad_open_joint(&m, cosine, sine);
    joints[i] = tfp_graft_product(&m, i ? &joints[i-1] : wrist);
  }
  double closest = INFINITY;
  for (unsigned i = 0; i < tfp_pad_counts[digit]; ++i) {
    const TfpPadProbe *probe = &tfp_pad_probes[digit][i];
    const float *m = joints[probe->joint].values;
    double p[3];
    for (unsigned j = 0; j < 3; ++j)
      p[j] = 1000*m[12+j] + .01*(probe->point[0]*m[j] + probe->point[1]*m[4+j] + probe->point[2]*m[8+j]);
    closest = fmin(closest,tfp_pad_distance(p[0],p[1],p[2]));
  }
  return closest;
}
static inline double tfp_pad_open_angle(unsigned digit, const TfpGraftMatrix local[3], const TfpGraftMatrix *wrist) {
  const double start = tfp_pad_clearance(digit,local,wrist,0);
  if (!(start < -.4)) return 0;
  const int angles[] = {-1,-2,-3,-4,-5,-6,-8};
  double best = start, selected = 0, previous = 0;
  for (unsigned i = 0; i < sizeof angles / sizeof angles[0]; ++i) {
    /* The small finger can be the first contact at the outer lip. Further
     * opening there creates a visible gap in the regular Liberator return. */
    if (digit == 0 && angles[i] < -3) break;
    const double gap = tfp_pad_clearance(digit,local,wrist,angles[i]);
    if (gap >= -.2) {
      double a = previous, b = angles[i];
      for (unsigned n = 0; n < 4; ++n) {
        const double mid = (a+b)*.5;
        if (tfp_pad_clearance(digit,local,wrist,mid) < -.2) a = mid;
        else b = mid;
      }
      return b;
    }
    if (gap > best) best = gap, selected = angles[i];
    previous = angles[i];
  }
  return best > start+.15 ? selected : 0;
}
#endif
