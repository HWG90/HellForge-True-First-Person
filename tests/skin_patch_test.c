/* Round 74: the skin messages (src/skin_patch.h): a message laid out as exe+0x4f1ea0 lays it out, recognised, matched to the
 * indices it was copied for, and one message's matrices copied over another's only when both are the same mesh's.
 *
 * Round 75: the two copies of a mesh carry different nodes (each copies the nodes its own dirty bits name: exe+0x1a5370 on the
 * workers, exe+0x4f2180 for World.update_unit), so a message is refilled from the unit's live world matrices instead
 * (tfp_skin_refill), in the copy's own layout (exe+0x4f20f0: each row of the message a column of the 4 x 4 matrix).
 *
 *   skin_patch_test */
#include "skin_patch.h"
#include "carry_presentation.h"
#include "carry_queue.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static unsigned checks;
#define CHECK(x) do { checks++; if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

/* A node with its payload at 0x20: header 0x18, indices right after, matrices 16-aligned after them (as exe+0x4f1ea0). */
static uint8_t *message(uint8_t *node, uint32_t id, const int32_t *indices, uint32_t count, float fill) {
  memset(node, 0, 4096);
  const uint16_t poff = 0x20;
  const uint32_t ioff = 0x18, moff = (ioff + count * 2 + 15) & ~15u, size = poff + moff + count * TFP_SKIN_MATRIX;
  memcpy(node + 8, &size, 4), memcpy(node + 0xe, &poff, 2);
  uint8_t *p = node + poff;
  const uint32_t type = TFP_SKIN_TYPE;
  memcpy(p, &type, 4), memcpy(p + 4, &id, 4), memcpy(p + 8, &count, 4), memcpy(p + 0xc, &moff, 4), memcpy(p + 0x10, &ioff, 4);
  for (uint32_t i = 0; i < count; i++) {
    const uint16_t n = (uint16_t)indices[i];
    memcpy(p + ioff + 2 * i, &n, 2);
    for (unsigned k = 0; k < 12; k++) { const float v = fill + (float)(i * 12 + k); memcpy(p + moff + i * TFP_SKIN_MATRIX + 4 * k, &v, 4); }
  }
  return node;
}
static float first(uint8_t *node, uint32_t i) {
  TfpSkinMessage m;
  float v;
  if (!tfp_skin_message(node, &m)) return -1;
  memcpy(&v, m.matrices + i * TFP_SKIN_MATRIX, 4);
  return v;
}

static TfpGraftMatrix rigid(float x, float y, float z) {
  return (TfpGraftMatrix){.values = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1}};
}

static void pack_palette_node(uint8_t *out, const TfpGraftMatrix *pose) {
  for (unsigned r = 0; r < 3; ++r)
    for (unsigned c = 0; c < 4; ++c) memcpy(out + 4*(4*r+c), &pose->values[4*c+r], 4);
}

static TfpGraftMatrix unpack_palette_node(const uint8_t *packed) {
  TfpGraftMatrix pose = {.values = {[15] = 1}};
  for (unsigned r = 0; r < 3; ++r)
    for (unsigned c = 0; c < 4; ++c) memcpy(&pose.values[4*c+r], packed + 4*(4*r+c), 4);
  return pose;
}

static void assert_matrix_close(TfpGraftMatrix a, TfpGraftMatrix b) {
  for (unsigned n = 0; n < 16; ++n) CHECK(fabsf(a.values[n] - b.values[n]) < 1e-4f);
}

static void test_carry_presentation(void) {
  const float half = 2.5f * TFP_PI / 360;
  const TfpQ rotation = tfp_q(sinf(half), 0, 0, cosf(half)), identity = tfp_q_identity();
  TfpCarryPresentation state = {0};
  TfpCarryBinding binding = {.scene = 1, .rig = 2, .weapon = 3};
  TfpQ shown;
  CHECK(!tfp_carry_presentation_step(&state, binding, 100, TFP_CARRY_STANDING, rotation, &shown));
  for (unsigned ms = 133; ms <= 265; ms += 33)
    CHECK(tfp_carry_presentation_step(&state, binding, ms, TFP_CARRY_STANDING, rotation, &shown));
  CHECK(tfp_carry_presentation_step(&state, binding, 267, TFP_CARRY_STANDING, rotation, &shown));
  CHECK(fabsf(shown.x - rotation.x) < 1e-6f);
  CHECK(tfp_carry_presentation_step(&state, binding, 300, TFP_CARRY_RELOAD, identity, &shown));
  CHECK(fabsf(shown.x - rotation.x) < 1e-6f); /* same correction on the first reload pose */
  CHECK(tfp_carry_presentation_step(&state, binding, 333, TFP_CARRY_RELOAD, identity, &shown));
  const float partial = shown.x;
  CHECK(partial > 0 && partial < rotation.x);
  CHECK(tfp_carry_presentation_step(&state, binding, 333, TFP_CARRY_RELOAD, identity, &shown));
  CHECK(fabsf(shown.x - partial) < 1e-7f);
  CHECK(tfp_carry_presentation_step(&state, binding, 366, TFP_CARRY_RELOAD, identity, &shown));
  CHECK(shown.x < partial);
  CHECK(tfp_carry_presentation_step(&state, binding, 399, TFP_CARRY_RELOAD, identity, &shown));
  CHECK(tfp_carry_presentation_step(&state, binding, 432, TFP_CARRY_RELOAD, identity, &shown));
  CHECK(!tfp_carry_presentation_step(&state, binding, 467, TFP_CARRY_RELOAD, identity, &shown));
  CHECK(shown.x == identity.x && shown.w == identity.w);
  CHECK(!tfp_carry_presentation_step(&state, binding, 480, TFP_CARRY_STANDING, rotation, &shown));
  CHECK(tfp_carry_presentation_step(&state, binding, 513, TFP_CARRY_STANDING, rotation, &shown));
  TfpCarryBinding replacement = binding;
  replacement.weapon++;
  CHECK(!tfp_carry_presentation_step(&state, replacement, 546, TFP_CARRY_RELOAD, identity, &shown));
  CHECK(!tfp_carry_presentation_step(&state, replacement, 579, TFP_CARRY_STANDING, rotation, &shown));
  CHECK(tfp_carry_presentation_step(&state, replacement, 612, TFP_CARRY_STANDING, rotation, &shown));
  CHECK(!tfp_carry_presentation_step(&state, replacement, 700, TFP_CARRY_RELOAD, identity, &shown));
  CHECK(!tfp_carry_presentation_step(&state, replacement, 720, TFP_CARRY_NATIVE, identity, &shown));

  TfpGraftMatrix view = rigid(30, 20, 520), pivot = rigid(30.1f, 20, 520);
  view.values[0] = 0, view.values[1] = 1, view.values[4] = -1, view.values[5] = 0;
  TfpGraftMatrix transform;
  CHECK(tfp_carry_presentation_transform(rotation, &view, &pivot, &transform));
  const TfpGraftMatrix new_pivot = tfp_graft_product(&pivot, &transform);
  for (unsigned i = 12; i <= 14; ++i) CHECK(fabsf(new_pivot.values[i] - pivot.values[i]) < 1e-4f);
  CHECK(transform.values[2] < -.04f && fabsf(transform.values[1]) < 1e-6f); /* view-local X maps to world Y */

  enum { B = TFP_SKIN_MATRIX };
  const uint32_t graphs[] = {71, 72, 73};
  uint8_t rig[3*B], receiver[B], attachments[2*B], shown_all[6*B], baseline[6*B];
  const TfpGraftMatrix left = rigid(30.20f, 20.30f, 520.40f), right = rigid(30.37f, 20, 520.16f);
  const TfpGraftMatrix gun = rigid(30.15f, 20.33f, 520.20f), optic = rigid(30.14f, 20.34f, 520.35f);
  const TfpGraftMatrix grip = rigid(30.20f, 20.30f, 520.40f);
  pack_palette_node(rig, &view), pack_palette_node(rig+B, &left), pack_palette_node(rig+2*B, &right);
  pack_palette_node(receiver, &gun), pack_palette_node(attachments, &optic), pack_palette_node(attachments+B, &grip);
  memcpy(baseline, rig, sizeof rig), memcpy(baseline+3*B, receiver, B), memcpy(baseline+4*B, attachments, sizeof attachments);
  const uint8_t moves_rig[] = {0, 1, 1};
  TfpCarryPalette palettes[] = {{rig, moves_rig, 71, 3}, {receiver, NULL, 72, 1}, {attachments, NULL, 73, 2}};
  CHECK(tfp_carry_copy_palettes(palettes, graphs, 3, &transform, shown_all, sizeof shown_all) == sizeof shown_all);
  CHECK(!memcmp(shown_all, baseline, B)); /* the rig's view is not part of the assembly */
  CHECK(memcmp(shown_all+B, baseline+B, B) && memcmp(shown_all+3*B, baseline+3*B, B));
  const TfpGraftMatrix new_gun = unpack_palette_node(shown_all+3*B);
  const TfpGraftMatrix relatives[] = {left, right, optic, grip};
  const unsigned offsets[] = {1, 2, 4, 5};
  for (unsigned i = 0; i < 4; ++i) {
    const TfpGraftMatrix posed = unpack_palette_node(shown_all+offsets[i]*B);
    assert_matrix_close(tfp_graft_relative(&posed, &new_gun), tfp_graft_relative(&relatives[i], &gun));
  }
  CHECK(!memcmp(rig, baseline, sizeof rig) && !memcmp(receiver, baseline+3*B, B) &&
        !memcmp(attachments, baseline+4*B, sizeof attachments));
  uint8_t history[12*B], previous_rifle[B];
  const TfpGraftMatrix previous_gun = rigid(30.14f, 20.30f, 520.18f);
  pack_palette_node(previous_rifle, &previous_gun);
  TfpCarryPalette previous[] = {{rig, moves_rig, 71, 3}, {previous_rifle, NULL, 72, 1}, {attachments, NULL, 73, 2}};
  const TfpQ half_rotation = tfp_slerp(identity, rotation, .5f);
  TfpGraftMatrix previous_transform;
  CHECK(tfp_carry_presentation_transform(half_rotation, &view, &pivot, &previous_transform));
  CHECK(tfp_carry_copy_palette_pair(palettes, previous, graphs, 3, &transform, &previous_transform,
                                    history, sizeof history) == sizeof history / 2);
  CHECK(!memcmp(shown_all, history, sizeof shown_all));
  assert_matrix_close(unpack_palette_node(history+9*B), tfp_graft_product(&previous_gun, &previous_transform));

  TfpCarryDrawGraph draw_graphs[3];
  const TfpCarryDraw draw = tfp_carry_prepare_draw(binding, 101, palettes, previous, graphs, 3, &transform,
                                                   &previous_transform, history, sizeof history, draw_graphs, 3);
  CHECK(draw.count == 3);
  const TfpCarryGraphView *arms = tfp_carry_draw_view(&draw, binding, 101, 71, 3, 3, rig, rig);
  const TfpCarryGraphView *gun_view = tfp_carry_draw_view(&draw, binding, 101, 72, 1, 1, receiver, previous_rifle);
  const TfpCarryGraphView *fitted = tfp_carry_draw_view(&draw, binding, 101, 73, 2, 2, attachments, attachments);
  CHECK(arms && gun_view && fitted);
  CHECK(arms->current_nodes == 3 && arms->previous_nodes == 3);
  CHECK(arms->dirty_capacity == 32 && arms->dirty[0] == 0xdu); /* the notifier ignores the view node */
  CHECK(gun_view->dirty[0] == 3 && fitted->dirty[0] == 7);
  CHECK(arms->current == history && fitted->current == history + 4*B);
  CHECK(gun_view->previous == history + 9*B);
  assert_matrix_close(unpack_palette_node(fitted->current), tfp_graft_product(&optic, &transform));
  assert_matrix_close(unpack_palette_node(gun_view->previous), tfp_graft_product(&previous_gun, &previous_transform));
  CHECK(!tfp_carry_draw_view(&draw, binding, 102, 73, 2, 2, attachments, attachments));
  CHECK(!tfp_carry_draw_view(&draw, replacement, 101, 73, 2, 2, attachments, attachments));
  CHECK(!tfp_carry_draw_view(&draw, binding, 101, 73, 1, 2, attachments, attachments));
  CHECK(!tfp_carry_draw_view(&draw, binding, 101, 73, 2, 1, attachments, attachments));
  CHECK(!tfp_carry_draw_view(&draw, binding, 101, 73, 2, 2, attachments, rig));
  CHECK(!tfp_carry_draw_view(&draw, binding, 101, 74, 2, 2, attachments, attachments));
  CHECK(!tfp_carry_prepare_draw(binding, 102, palettes, previous, graphs, 3, &transform, &previous_transform,
                                history, sizeof history, draw_graphs, 2).count);

  previous[1].source = history; /* cannot overwrite a previous source while preparing current */
  CHECK(!tfp_carry_copy_palette_pair(palettes, previous, graphs, 3, &transform, &previous_transform,
                                     history, sizeof history));
  previous[1].source = previous_rifle;
  previous[2].nodes = 1;
  CHECK(!tfp_carry_copy_palette_pair(palettes, previous, graphs, 3, &transform, &previous_transform,
                                     history, sizeof history));
  previous[2].nodes = 2;
  previous[0].moves = NULL; /* the view may not be moved in the previous draw */
  CHECK(!tfp_carry_copy_palette_pair(palettes, previous, graphs, 3, &transform, &previous_transform,
                                     history, sizeof history));
  const TfpCarryDraw failed = tfp_carry_prepare_draw(binding, 102, palettes, previous, graphs, 3, &transform,
                                                     &previous_transform, history, sizeof history, draw_graphs, 3);
  CHECK(!failed.count && !tfp_carry_draw_view(&failed, binding, 102, 73, 2, 2, attachments, attachments));
  CHECK(!tfp_carry_copy_palettes(palettes, graphs, 3, &transform, shown_all, sizeof shown_all - 1));
  CHECK(!tfp_carry_copy_palettes(palettes, graphs, 3, &transform, rig, sizeof shown_all));
  palettes[2].graph = 74;
  CHECK(!tfp_carry_copy_palettes(palettes, graphs, 3, &transform, shown_all, sizeof shown_all));
  palettes[2].graph = 73;
  palettes[2].source = NULL;
  CHECK(!tfp_carry_copy_palettes(palettes, graphs, 3, &transform, shown_all, sizeof shown_all));
}

static void test_carry_dirty_vector(void) {
  static uint8_t native[TFP_SKIN_MAX_NODES * TFP_SKIN_MATRIX], copies[2 * sizeof native];
  static const uint8_t moves[TFP_SKIN_MAX_NODES] = {[30] = 1, [31] = 1, [TFP_SKIN_MAX_NODES - 1] = 1};
  const uint32_t graph = 71;
  const TfpCarryPalette palette = {native, moves, graph, TFP_SKIN_MAX_NODES};
  const TfpGraftMatrix identity = rigid(0, 0, 0), previous = rigid(0.25f, 0, 0);
  for (unsigned i = 0; i < palette.nodes; ++i) pack_palette_node(native + i * TFP_SKIN_MATRIX, &identity);
  const TfpCarryBinding binding = {.scene = 1, .rig = 2, .weapon = 3};
  TfpCarryDrawGraph storage;
  const TfpCarryDraw draw = tfp_carry_prepare_draw(binding, 7, &palette, &palette, &graph, 1, &identity,
                                                   &previous, copies, sizeof copies, &storage, 1);
  const TfpCarryGraphView *view = tfp_carry_draw_view(&draw, binding, 7, graph, palette.nodes, palette.nodes, native, native);
  CHECK(view && view->dirty_capacity == 544);
  CHECK(view->dirty[0] == (UINT32_C(1) << 31 | 1) && view->dirty[1] == 1);
  for (unsigned i = 2; i < TFP_CARRY_DIRTY_WORDS - 1; ++i) CHECK(view->dirty[i] == 0);
  CHECK(view->dirty[TFP_CARRY_DIRTY_WORDS - 1] == 1);
  CHECK(!memcmp(view->current, native, sizeof native));
  CHECK(memcmp(view->previous + 31 * TFP_SKIN_MATRIX, native + 31 * TFP_SKIN_MATRIX, TFP_SKIN_MATRIX));
}

static void test_carry_anchor(void) {
  TfpCarryAnchor anchor = {0};
  TfpCarryBinding binding = {.scene = 1, .rig = 2, .weapon = 3};
  TfpGraftMatrix view, local, transform;
  const float view_yaw[] = {0, 0, sinf(.6f), cosf(.6f)};
  const float hip_pitch[] = {sinf(.015f), 0, 0, cosf(.015f)};
  tfp_graft_axes(view_yaw, &view);
  tfp_graft_axes(hip_pitch, &local);
  view.values[12] = 30;
  TfpGraftMatrix placement = view;
  placement.values[13] = 2;
  CHECK(!tfp_carry_anchor_update(&anchor, binding, 100, TFP_CARRY_STANDING, &view, &placement, &transform));
  TfpGraftMatrix moved = tfp_graft_product(&local, &placement);
  for (unsigned now = 133; now <= 265; now += 33)
    CHECK(tfp_carry_anchor_update(&anchor, binding, now, TFP_CARRY_STANDING, &view, &moved, &transform));
  CHECK(tfp_carry_anchor_update(&anchor, binding, 300, TFP_CARRY_STANDING, &view, &moved, &transform));
  assert_matrix_close(tfp_graft_product(&moved, &transform), placement);

  TfpGraftMatrix release;
  CHECK(tfp_carry_anchor_update(&anchor, binding, 316, TFP_CARRY_RELOAD, &view, &moved, &release));
  assert_matrix_close(release, transform);
  for (unsigned now = 349; now <= 481; now += 33)
    CHECK(tfp_carry_anchor_update(&anchor, binding, now, TFP_CARRY_RELOAD, &view, &moved, &release));
  CHECK(tfp_carry_anchor_update(&anchor, binding, 483, TFP_CARRY_RELOAD, &view, &moved, &release));
  assert_matrix_close(release, rigid(0, 0, 0));
  CHECK(!tfp_carry_anchor_update(&anchor, binding, 499, TFP_CARRY_RELOAD, &view, &moved, &release));

  CHECK(!tfp_carry_anchor_update(&anchor, binding, 515, TFP_CARRY_STANDING, &view, &placement, &transform));
  CHECK(tfp_carry_anchor_update(&anchor, binding, 548, TFP_CARRY_STANDING, &view, &moved, &transform));
  CHECK(tfp_carry_anchor_update(&anchor, binding, 680, TFP_CARRY_RELOAD, &view, &moved, &release));
  assert_matrix_close(release, rigid(0, 0, 0));
  CHECK(!tfp_carry_anchor_update(&anchor, binding, 713, TFP_CARRY_RELOAD, &view, &moved, &release));

  CHECK(!tfp_carry_anchor_update(&anchor, binding, 746, TFP_CARRY_STANDING, &view, &placement, &transform));
  CHECK(tfp_carry_anchor_update(&anchor, binding, 779, TFP_CARRY_STANDING, &view, &moved, &transform));
  ++binding.weapon;
  CHECK(!tfp_carry_anchor_update(&anchor, binding, 911, TFP_CARRY_RELOAD, &view, &moved, &release));
  CHECK(!anchor.has_rest);
}

static void test_carry_rig_mask(void) {
  uint32_t links[TFP_GRAFT_RIG_NODES] = {
    [4] = 1, [5] = (4u << 16) | 1, [7] = (5u << 16) | 1, [8] = (7u << 16) | 1,
    [13] = (7u << 16) | 1, [34] = (7u << 16) | 1, [50] = (4u << 16) | 1, [59] = (4u << 16) | 1,
  };
  uint8_t moves[TFP_GRAFT_RIG_NODES] = {0};
  CHECK(tfp_carry_rig_mask(links, moves));
  CHECK(moves[5] && moves[7] && moves[8] && moves[13] && moves[34]);
  CHECK(!moves[4] && !moves[50] && !moves[59]);
  links[34] = (34u << 16) | 1;
  CHECK(!tfp_carry_rig_mask(links, moves));
  links[34] = (4u << 16) | 1;
  CHECK(!tfp_carry_rig_mask(links, moves));
  links[34] = (7u << 16) | 1, links[50] = (5u << 16) | 1;
  CHECK(!tfp_carry_rig_mask(links, moves));
}

static void test_carry_producer_copies(void) {
  TfpGraftMatrix rig[] = {rigid(1, 2, 3), rigid(4, 5, 6)};
  TfpGraftMatrix weapon[] = {rigid(7, 8, 9)}, optic[] = {rigid(2, 4, 6)};
  TfpGraftMatrix scratch[4];
  const uint32_t ids[] = {11, 12, 13};
  const uint8_t move_rig[] = {0, 1};
  const uint8_t *moves[] = {move_rig, NULL, NULL};
  const float update_data[4] = {2, 4, 8, 16};
  const TfpCarryCopyGraph native[] = {{.id = 11, .nodes = 2, .worlds = rig},
                                    {.id = 12, .nodes = 1, .worlds = weapon},
                                    {.id = 13, .nodes = 1, .worlds = optic, .update_data = update_data}};
  const TfpGraftMatrix correction = rigid(0.5f, -0.25f, 0);
  TfpCarryCopyGraph copies[3];
  CHECK(tfp_carry_prepare_graph_copies(native, ids, moves, 3, &correction, scratch, 4, copies));
  CHECK(copies[0].worlds == scratch && copies[1].worlds == scratch + 2 && copies[2].worlds == scratch + 3);
  CHECK(copies[2].id == 13 && copies[0].nodes == 2 && copies[2].update_data == update_data);
  CHECK(!memcmp(copies[0].worlds, rig, sizeof *rig)); /* the camera stays in the engine pose */
  assert_matrix_close(copies[0].worlds[1], rigid(4.5f, 4.75f, 6));
  assert_matrix_close(copies[1].worlds[0], rigid(7.5f, 7.75f, 9));
  assert_matrix_close(copies[2].worlds[0], rigid(2.5f, 3.75f, 6));
  assert_matrix_close(rig[1], rigid(4, 5, 6));
  assert_matrix_close(weapon[0], rigid(7, 8, 9));
  assert_matrix_close(optic[0], rigid(2, 4, 6));
  CHECK(!tfp_carry_prepare_graph_copies(native, ids, moves, 3, &correction, scratch, 3, copies));
  CHECK(!tfp_carry_prepare_graph_copies(native, ids, moves, 3, &correction, weapon, 4, copies));
  CHECK(!tfp_carry_prepare_graph_copies(native, ids, moves, 3, &correction, scratch, 4, (TfpCarryCopyGraph *)native));
  const uint32_t replaced[] = {11, 12, 31};
  CHECK(!tfp_carry_prepare_graph_copies(native, replaced, moves, 3, &correction, scratch, 4, copies));
  memset(copies, 0, sizeof copies);
  optic[0].values[5] = NAN;
  CHECK(!tfp_carry_prepare_graph_copies(native, ids, moves, 3, &correction, scratch, 4, copies));
  CHECK(!copies[0].worlds && !copies[1].worlds && !copies[2].worlds);
}

static void test_carry_queue_plan(void) {
  const uint32_t ids[] = {11, 12, 13};
  const TfpGraftMatrix rig[] = {rigid(1, 0, 0), rigid(2, 0, 0), rigid(3, 0, 0)};
  const TfpGraftMatrix receiver[] = {rigid(4, 0, 0), rigid(5, 0, 0), rigid(6, 0, 0)};
  const TfpGraftMatrix optic[] = {rigid(7, 0, 0), rigid(8, 0, 0)};
  const uint8_t rig_moves[] = {0, 1, 1};
  const uint8_t *moves[] = {rig_moves, NULL, NULL};
  const TfpCarryCopyGraph native[] = {{.id = 11, .nodes = 3, .worlds = rig},
                                    {.id = 12, .nodes = 3, .worlds = receiver},
                                    {.id = 13, .nodes = 2, .worlds = optic}};
  const TfpGraftMatrix correction = rigid(.25f, 0, 0);
  TfpGraftMatrix scratch[8];
  TfpCarryCopyGraph graphs[3];
  CHECK(tfp_carry_prepare_graph_copies(native, ids, moves, 3, &correction, scratch, 8, graphs));

  const uintptr_t queue = 0x10000, other_queue = 0x20000;
  const int32_t eye_and_hand[] = {0, 1}, all[] = {0, 1, 2}, hand_and_port[] = {1, 2};
  const int32_t invalid[] = {0, 3};
  static uint8_t packets[6][4096];
  TfpCarryQueueMessage messages[6];
  TfpCarryQueueEdit edits[6];
  TfpCarryMissingNodes missing[3];
  for (unsigned expanded = 0; expanded <= 1; ++expanded) {
    const unsigned count = expanded ? 5 : 3;
    message(packets[0], 12, hand_and_port, 2, 10);
    message(packets[1], 11, eye_and_hand, 2, 20);
    message(packets[2], 99, all, 3, 30);
    message(packets[3], 12, all, 3, 40);
    message(packets[4], 13, all, 2, 50);
    message(packets[5], 12, invalid, 2, 60);
    for (unsigned i = 0; i < 6; ++i) {
      CHECK(tfp_skin_message(packets[i], &messages[i].skin));
      messages[i].queue = i == 2 ? other_queue : queue;
    }

    uint8_t original_view[TFP_SKIN_MATRIX];
    memcpy(original_view, messages[1].skin.matrices, sizeof original_view);
    messages[3].queue = 0;
    CHECK(!tfp_carry_plan_pool(messages, 5, graphs, moves, 3, edits, missing));
    CHECK(first(packets[0], 0) == 10);
    messages[3].queue = other_queue;
    CHECK(!tfp_carry_plan_pool(messages, 6, graphs, moves, 3, edits, missing));
    CHECK(first(packets[3], 0) == 40);

    CHECK(tfp_carry_plan_pool(messages, count, graphs, moves, 3, edits, missing));
    CHECK(first(packets[0], 0) == 10 && first(packets[1], 1) == 32); /* detached updates can be prepared first */
    CHECK(missing[0].count == 1 && missing[0].indices[0] == 2);
    CHECK(missing[1].count == (expanded ? 0 : 1));
    CHECK(missing[1].queue == queue);
    CHECK(expanded || missing[1].indices[0] == 0);
    CHECK(missing[2].count == (expanded ? 0 : 2));
    CHECK(expanded || (missing[2].indices[0] == 0 && missing[2].indices[1] == 1));
    tfp_carry_apply_queue(edits, count);
    CHECK(!memcmp(original_view, messages[1].skin.matrices, sizeof original_view));
    CHECK(first(packets[2], 0) == 30);
    assert_matrix_close(unpack_palette_node(messages[0].skin.matrices), graphs[1].worlds[1]);
    assert_matrix_close(unpack_palette_node(messages[1].skin.matrices + TFP_SKIN_MATRIX), graphs[0].worlds[1]);
    if (expanded) {
      assert_matrix_close(unpack_palette_node(messages[3].skin.matrices + TFP_SKIN_MATRIX), graphs[1].worlds[1]);
      assert_matrix_close(unpack_palette_node(messages[4].skin.matrices), graphs[2].worlds[0]);
    }
  }
}

typedef struct TestCarryAllocator {
  TfpCarryNativePool *pool;
  unsigned count, fail_at, recycle_at;
  _Alignas(16) uint8_t packets[4][4096];
} TestCarryAllocator;

static void test_carry_init_queue(TfpCarryNativeQueue *queue, TestCarryAllocator *allocator, uint32_t kind) {
  *queue = (TfpCarryNativeQueue){.allocator = allocator, .kind = kind};
  queue->tail = queue->reader = &queue->first;
}

static void test_carry_link(TfpCarryNativeQueue *queue, uint8_t *packet) {
  TfpCarryQueueLink *link = (TfpCarryQueueLink *)(void *)packet;
  queue->tail->next = link;
  queue->tail = link;
}

static void __attribute__((ms_abi)) test_carry_write_indices(TfpCarryNativeQueue *queue, const TfpCarryCopyGraph *graph,
                                                           const int32_t *indices, uint32_t count) {
  TestCarryAllocator *allocator = queue->allocator;
  const unsigned attempt = ++allocator->count;
  CHECK(attempt <= 4);
  if (attempt == allocator->fail_at) return;
  uint8_t *packet = message(allocator->packets[attempt - 1], graph->id, indices, count, 0);
  TfpSkinMessage skin;
  CHECK(tfp_skin_message(packet, &skin));
  for (uint32_t i = 0; i < count; ++i)
    tfp_skin_pack_world(skin.matrices + i * TFP_SKIN_MATRIX, (const uint8_t *)&graph->worlds[indices[i]]);
  test_carry_link(queue, packet);
  if (attempt == allocator->recycle_at) ++allocator->pool->generation;
}

static uint32_t __attribute__((ms_abi)) test_carry_add_worker(TfpCarryNativePool *pool, uint32_t count, uint32_t kind) {
  CHECK(count == 1 && kind == 3 && pool->queues < pool->capacity);
  uint32_t i = pool->queues++;
  test_carry_init_queue(&pool->chunks[i / 16][i % 16], pool->message_allocator, kind);
  return i;
}

static void test_carry_native_pool(void) {
  TfpCarryNativePool pool = {.generation = 42, .queues = 2, .capacity = 16};
  const TfpCarryNativeScene scene = {.pool = &pool};
  TestCarryAllocator allocator = {.pool = &pool};
  TfpCarryNativeQueue worker[16];
  pool.chunks[0] = worker;
  test_carry_init_queue(&pool.first, &allocator, 0);
  test_carry_init_queue(&pool.last, &allocator, 0);
  test_carry_init_queue(&worker[0], &allocator, 3);
  test_carry_init_queue(&worker[1], &allocator, 3);
  const int32_t subset[] = {1, 2}, view_and_arm[] = {0, 1};
  _Alignas(16) uint8_t receiver_msg[4096], rig_msg[4096], other_msg[4096], serial_msg[4096];
  test_carry_link(&worker[0], message(receiver_msg, 12, subset, 2, 20));
  test_carry_link(&worker[0], message(rig_msg, 11, view_and_arm, 2, 30));
  test_carry_link(&worker[1], message(other_msg, 99, subset, 2, 40));
  const TfpGraftMatrix rig[] = {rigid(1, 0, 0), rigid(2, 0, 0), rigid(3, 0, 0)};
  const TfpGraftMatrix receiver[] = {rigid(4, 0, 0), rigid(5, 0, 0), rigid(6, 0, 0)};
  const TfpGraftMatrix optic[] = {rigid(7, 0, 0), rigid(8, 0, 0)};
  const TfpCarryCopyGraph graphs[] = {{.id = 11, .nodes = 3, .worlds = rig},
                                    {.id = 12, .nodes = 3, .worlds = receiver},
                                    {.id = 13, .nodes = 2, .worlds = optic}};
  const uint8_t rig_mask[] = {0, 1, 1};
  const uint8_t *moves[] = {rig_mask, NULL, NULL};
  TfpCarryQueueMessage messages[8];
  TfpCarryQueueEdit edits[8];
  TfpCarryMissingNodes missing[3];
  TfpCarryQueueWork work = {.messages = messages, .edits = edits, .missing = missing,
                            .message_capacity = 8, .graph_capacity = 3};
  TfpCarryQueueLink *tail = worker[0].tail;
  test_carry_link(&pool.last, message(serial_msg, 12, subset, 2, 50));
  work.message_capacity = 2;
  CHECK(!tfp_carry_update_pool(&scene, graphs, moves, 3, work, test_carry_write_indices));
  CHECK(allocator.count == 0 && worker[0].tail == tail && first(receiver_msg, 0) == 20);
  work.message_capacity = 8;
  test_carry_init_queue(&pool.last, &allocator, 0);
  const uint32_t metadata_in_matrices = 0x20;
  memcpy(receiver_msg + 0x20 + 0x14, &metadata_in_matrices, sizeof metadata_in_matrices);
  CHECK(!tfp_carry_update_pool(&scene, graphs, moves, 3, work, test_carry_write_indices));
  CHECK(allocator.count == 0 && !tail->next && first(receiver_msg, 0) == 20);
  memset(receiver_msg + 0x20 + 0x14, 0, sizeof metadata_in_matrices);
  worker[1].reader = worker[1].tail;
  CHECK(tfp_carry_update_pool_result(&scene, graphs, moves, 3, work, test_carry_write_indices) == TFP_QUEUE_SCAN);
  CHECK(allocator.count == 0 && !tail->next && first(rig_msg, 1) == 42);
  worker[1].reader = &worker[1].first;
  allocator.fail_at = 2;
  CHECK(!tfp_carry_update_pool(&scene, graphs, moves, 3, work, test_carry_write_indices));
  CHECK(worker[0].tail == tail && !tail->next && first(receiver_msg, 0) == 20);
  allocator.fail_at = 0, allocator.count = 0, allocator.recycle_at = 3;
  CHECK(!tfp_carry_update_pool(&scene, graphs, moves, 3, work, test_carry_write_indices));
  CHECK(pool.generation == 43 && worker[0].tail == tail && !tail->next && first(rig_msg, 1) == 42);
  allocator.recycle_at = 0, allocator.count = 0;
  CHECK(tfp_carry_update_pool(&scene, graphs, moves, 3, work, test_carry_write_indices));
  CHECK(allocator.count == 3 && tail->next == (TfpCarryQueueLink *)(void *)allocator.packets[0] &&
        worker[0].tail == (TfpCarryQueueLink *)(void *)allocator.packets[2] && !worker[0].tail->next);
  CHECK(first(rig_msg, 0) == 30 && first(other_msg, 0) == 40);
  TfpSkinMessage corrected;
  CHECK(tfp_skin_message(receiver_msg, &corrected));
  assert_matrix_close(unpack_palette_node(corrected.matrices), receiver[1]);
  CHECK(tfp_skin_message(allocator.packets[2], &corrected) && corrected.id == 13 && corrected.count == 2);
  assert_matrix_close(unpack_palette_node(corrected.matrices), optic[0]);

  test_carry_init_queue(&worker[0], &allocator, 3);
  test_carry_init_queue(&worker[1], &allocator, 4);
  test_carry_link(&worker[0], message(receiver_msg, 12, subset, 2, 20));
  test_carry_link(&worker[1], message(rig_msg, 11, view_and_arm, 2, 30));
  test_carry_link(&pool.last, message(serial_msg, 12, subset, 2, 50));
  allocator.count = 0, allocator.fail_at = 3;
  CHECK(!tfp_carry_update_pool(&scene, graphs, moves, 3, work, test_carry_write_indices));
  CHECK(!worker[0].tail->next && !worker[1].tail->next && first(serial_msg, 0) == 50);
  CHECK(first(receiver_msg, 0) == 20 && first(rig_msg, 1) == 42);
  allocator.count = 0, allocator.fail_at = 0;
  CHECK(tfp_carry_update_pool(&scene, graphs, moves, 3, work, test_carry_write_indices));
  CHECK(allocator.count == 3 && worker[1].tail == (TfpCarryQueueLink *)(void *)allocator.packets[0] &&
        worker[0].tail == (TfpCarryQueueLink *)(void *)allocator.packets[2]);
  CHECK(tfp_skin_message(receiver_msg, &corrected));
  TfpSkinMessage serial;
  CHECK(tfp_skin_message(serial_msg, &serial) && !memcmp(serial.matrices, corrected.matrices, 2 * TFP_SKIN_MATRIX));

  /* A magazine with no queued nodes may use this receiver's worker.
   * The receiver's two original palette entries must remain identical. */
  test_carry_init_queue(&worker[0], &allocator, 3);
  test_carry_init_queue(&worker[1], &allocator, 3);
  test_carry_init_queue(&pool.last, &allocator, 0);
  const TfpCarryCopyGraph lift[] = {graphs[2], graphs[1]};
  const uint8_t unchanged[] = {0, 0, 0};
  const uint8_t *lift_moves[] = {NULL, unchanged};
  allocator.count = 0;
  CHECK(tfp_carry_update_pool_result(&scene, lift, lift_moves, 2, work, test_carry_write_indices) == TFP_QUEUE_NO_GRAPH);
  test_carry_link(&worker[1], message(receiver_msg, 12, subset, 2, 20));
  CHECK(tfp_skin_message(receiver_msg, &corrected));
  uint8_t before[2 * TFP_SKIN_MATRIX];
  memcpy(before, corrected.matrices, sizeof before);
  CHECK(tfp_carry_update_pool(&scene, lift, lift_moves, 2, work, test_carry_write_indices));
  CHECK(!memcmp(before, corrected.matrices, sizeof before) && allocator.count == 1 &&
        worker[1].tail == (TfpCarryQueueLink *)(void *)allocator.packets[0] && !worker[0].first.next);
  CHECK(tfp_skin_message(allocator.packets[0], &corrected) && corrected.id == lift[0].id && corrected.count == 2);
  assert_matrix_close(unpack_palette_node(corrected.matrices), optic[0]);

  test_carry_init_queue(&worker[1], &allocator, 3);
  test_carry_link(&worker[0], message(rig_msg, 11, view_and_arm, 2, 30));
  CHECK(tfp_skin_message(rig_msg, &corrected));
  memcpy(before, corrected.matrices, sizeof before);
  allocator.count = 0;
  const TfpCarryCopyGraph rig_lift[] = {graphs[2], graphs[1], graphs[0]};
  const uint8_t *rig_moves[] = {NULL, unchanged, unchanged};
  CHECK(tfp_carry_update_pool_result(&scene, rig_lift, rig_moves, 3, work, test_carry_write_indices) == TFP_QUEUE_OK);
  CHECK(!memcmp(before, corrected.matrices, sizeof before) && allocator.count == 1 &&
        worker[0].tail == (TfpCarryQueueLink *)(void *)allocator.packets[0] && !worker[1].first.next);
  CHECK(tfp_skin_message(allocator.packets[0], &corrected) && corrected.id == rig_lift[0].id && corrected.count == 2);

  /* At redraw the dressed glove can have a packet before its rig.
   * Stage the two masked rig nodes on that worker and keep the view node. */
  test_carry_init_queue(&worker[0], &allocator, 3);
  test_carry_init_queue(&worker[1], &allocator, 3);
  test_carry_link(&worker[0], message(other_msg, 13, view_and_arm, 2, 40));
  const TfpCarryCopyGraph redraw[] = {graphs[0], graphs[2]};
  const uint8_t glove_mask[] = {0, 1};
  const uint8_t *redraw_moves[] = {rig_mask, glove_mask};
  const TfpCarryQueueLink *glove_tail = worker[0].tail;
  allocator.count = 0;
  work.required_graphs = 1;
  CHECK(tfp_carry_update_pool_result(&scene, redraw, redraw_moves, 2, work, test_carry_write_indices) == TFP_QUEUE_REQUIRED);
  CHECK(allocator.count == 0 && !glove_tail->next && first(other_msg, 1) == 52);
  work.required_graphs = 0;
  allocator.fail_at = 1;
  CHECK(tfp_carry_update_pool_result(&scene, redraw, redraw_moves, 2, work, test_carry_write_indices) == TFP_QUEUE_APPEND);
  CHECK(!glove_tail->next && first(other_msg, 0) == 40 && first(other_msg, 1) == 52);
  allocator.count = 0;
  allocator.fail_at = 0;
  CHECK(tfp_carry_update_pool_result(&scene, redraw, redraw_moves, 2, work, test_carry_write_indices) == TFP_QUEUE_OK);
  CHECK(allocator.count == 1 && worker[0].tail == (TfpCarryQueueLink *)(void *)allocator.packets[0]);
  CHECK(first(other_msg, 0) == 40);
  CHECK(tfp_skin_message(other_msg, &corrected));
  assert_matrix_close(unpack_palette_node(corrected.matrices + TFP_SKIN_MATRIX), optic[1]);
  CHECK(tfp_skin_message(allocator.packets[0], &corrected) && corrected.id == redraw[0].id && corrected.count == 2);
  CHECK(corrected.indices[0] == 1 && corrected.indices[1] == 2);
  assert_matrix_close(unpack_palette_node(corrected.matrices), rig[1]);
  assert_matrix_close(unpack_palette_node(corrected.matrices + TFP_SKIN_MATRIX), rig[2]);

  test_carry_init_queue(&worker[0], &allocator, 4);
  test_carry_link(&worker[0], message(other_msg, 99, subset, 2, 40));
  CHECK(tfp_carry_submit_missing_magazine(&scene, lift, test_carry_write_indices) == TFP_QUEUE_NO_GRAPH);
  worker[0].kind = 3;
  allocator.count = 0;
  allocator.recycle_at = 1;
  CHECK(tfp_carry_submit_missing_magazine(&scene, lift, test_carry_write_indices) == TFP_QUEUE_CHANGED);
  CHECK(worker[0].tail == (TfpCarryQueueLink *)(void *)other_msg && !worker[0].tail->next);
  allocator.recycle_at = 0;
  allocator.count = 0;
  CHECK(tfp_carry_submit_missing_magazine(&scene, lift, test_carry_write_indices) == TFP_QUEUE_OK);
  CHECK(allocator.count == 1 && first(other_msg, 0) == 40 && first(other_msg, 1) == 52);
  CHECK(tfp_skin_message(allocator.packets[0], &corrected) && corrected.id == lift[0].id && corrected.count == 2);
  assert_matrix_close(unpack_palette_node(corrected.matrices), optic[0]);

  pool.message_allocator = &allocator;
  CHECK(tfp_carry_create_magazine_worker(&scene, lift, test_carry_write_indices, test_carry_add_worker) == TFP_QUEUE_NO_GRAPH);
  pool.queues = 0;
  allocator.count = 0;
  allocator.recycle_at = 1;
  CHECK(tfp_carry_create_magazine_worker(&scene, lift, test_carry_write_indices, test_carry_add_worker) == TFP_QUEUE_CHANGED);
  CHECK(pool.queues == 0);
  allocator.count = allocator.recycle_at = 0;
  allocator.fail_at = 1;
  CHECK(tfp_carry_create_magazine_worker(&scene, lift, test_carry_write_indices, test_carry_add_worker) == TFP_QUEUE_APPEND);
  CHECK(pool.queues == 0);
  allocator.count = allocator.fail_at = 0;
  CHECK(tfp_carry_create_magazine_worker(&scene, lift, test_carry_write_indices, test_carry_add_worker) == TFP_QUEUE_OK);
  CHECK(pool.queues == 1 && worker[0].tail == (TfpCarryQueueLink *)(void *)allocator.packets[0]);
  CHECK(worker[0].first.next == worker[0].tail && worker[0].reader == &worker[0].first && !worker[0].tail->next);
  CHECK(tfp_skin_message(allocator.packets[0], &corrected) && corrected.id == lift[0].id && corrected.count == 2);
  assert_matrix_close(unpack_palette_node(corrected.matrices), optic[0]);

  /* Moving, Steady arms off: the pool contains other workers only. */
  test_carry_init_queue(&worker[0], &allocator, 4);
  test_carry_link(&worker[0], message(other_msg, 99, subset, 2, 40));
  CHECK(tfp_carry_create_magazine_worker(&scene, lift, test_carry_write_indices, test_carry_add_worker) == TFP_QUEUE_OK);
  CHECK(pool.queues == 2 && worker[1].kind == 3 && worker[1].first.next == worker[1].tail);
  CHECK(worker[0].tail == (TfpCarryQueueLink *)(void *)other_msg && !worker[0].tail->next && first(other_msg, 1) == 52);
  CHECK(tfp_skin_message((uint8_t *)worker[1].tail, &corrected) && corrected.id == lift[0].id);
  assert_matrix_close(unpack_palette_node(corrected.matrices), optic[0]);

  /* The first redraw has other work but no packet for the bound rig
   * or glove. Deliver their masked nodes together, before the next draw. */
  pool.queues = 1;
  test_carry_init_queue(&worker[0], &allocator, 4);
  test_carry_link(&worker[0], message(other_msg, 99, subset, 2, 40));
  const TfpCarryQueueLink *unrelated_tail = worker[0].tail;
  allocator.count = 0;
  CHECK(tfp_carry_update_pool_result(&scene, redraw, redraw_moves, 2, work, test_carry_write_indices) == TFP_QUEUE_NO_GRAPH);
  CHECK(tfp_carry_submit_missing_graphs(&scene, redraw, redraw_moves, 2, test_carry_write_indices) == TFP_QUEUE_NO_GRAPH);
  allocator.fail_at = 2;
  CHECK(tfp_carry_create_skin_worker(&scene, redraw, redraw_moves, 2,
      test_carry_write_indices, test_carry_add_worker) == TFP_QUEUE_APPEND);
  CHECK(pool.queues == 1 && worker[0].tail == unrelated_tail && !unrelated_tail->next);
  allocator.count = allocator.fail_at = 0;
  CHECK(tfp_carry_create_skin_worker(&scene, redraw, redraw_moves, 2,
      test_carry_write_indices, test_carry_add_worker) == TFP_QUEUE_OK);
  CHECK(pool.queues == 2 && worker[1].kind == 3 && worker[1].first.next->next == worker[1].tail);
  CHECK(first(other_msg, 0) == 40 && first(other_msg, 1) == 52);
  CHECK(tfp_skin_message((uint8_t *)worker[1].first.next, &corrected) && corrected.id == redraw[0].id && corrected.count == 2);
  CHECK(corrected.indices[0] == 1 && corrected.indices[1] == 2);
  CHECK(tfp_skin_message((uint8_t *)worker[1].tail, &corrected) && corrected.id == redraw[1].id && corrected.count == 1);
  CHECK(corrected.indices[0] == 1);
  assert_matrix_close(unpack_palette_node(corrected.matrices), optic[1]);

  pool.queues = 1;
  worker[0].kind = 3;
  allocator.count = 0, allocator.fail_at = 2;
  CHECK(tfp_carry_submit_missing_graphs(&scene, redraw, redraw_moves, 2, test_carry_write_indices) == TFP_QUEUE_APPEND);
  CHECK(pool.queues == 1 && worker[0].tail == unrelated_tail && !unrelated_tail->next);
  allocator.count = allocator.fail_at = 0;
  CHECK(tfp_carry_submit_missing_graphs(&scene, redraw, redraw_moves, 2, test_carry_write_indices) == TFP_QUEUE_OK);
  CHECK(pool.queues == 1 && unrelated_tail->next->next == worker[0].tail);
  CHECK(tfp_skin_message((uint8_t *)worker[0].tail, &corrected) && corrected.id == redraw[1].id && corrected.count == 1);
  CHECK(corrected.indices[0] == 1);
}

int main(void) {
  static uint8_t a[4096], b[4096], c[4096];
  const int32_t idx[5] = {0, 7, 10, 12, 13}, other[5] = {0, 7, 10, 12, 14};
  TfpSkinMessage m;
  message(a, 0x55, idx, 5, 1000), message(b, 0x55, idx, 5, 0);
  CHECK(tfp_skin_message(a, &m) && m.count == 5 && m.id == 0x55 && m.indices[4] == 13);
  CHECK(tfp_skin_message_of(a, idx, 5) && !tfp_skin_message_of(a, other, 5) && !tfp_skin_message_of(a, idx, 4));
  CHECK(tfp_skin_patch(a, b) == 1 && first(a, 0) == 0.0f && first(a, 4) == 48.0f); /* the game's message carries the reach's matrices */
  message(a, 0x55, idx, 5, 1000), message(c, 0x56, idx, 5, 0);
  CHECK(tfp_skin_patch(a, c) == 0 && first(a, 0) == 1000.0f); /* another mesh (id): untouched */
  message(c, 0x55, other, 5, 0);
  CHECK(tfp_skin_patch(a, c) == 0 && first(a, 0) == 1000.0f); /* other nodes: untouched */
  message(c, 0x55, idx, 4, 0);
  CHECK(tfp_skin_patch(a, c) == 0); /* another count */
  uint32_t type = 3;
  message(c, 0x55, idx, 5, 0), memcpy(c + 0x20, &type, 4);
  CHECK(tfp_skin_patch(a, c) == -1 && !tfp_skin_message(c, &m)); /* not a skin message */
  uint32_t small = 0x40;
  message(c, 0x55, idx, 5, 0), memcpy(c + 8, &small, 4);
  CHECK(!tfp_skin_message(c, &m)); /* the matrices would run past the node */
  CHECK(!tfp_skin_message(NULL, &m));
  { /* round 75: refilled from the live world matrices, whatever nodes the message carries */
    static float worlds[16 * 16];
    for (unsigned i = 0; i < 16 * 16; i++) worlds[i] = (float)i;
    const int32_t some[3] = {2, 7, 15};
    message(a, 0x55, some, 3, 1000);
    CHECK(tfp_skin_refill(a, (const uint8_t *)worlds, 16) == 3);
    CHECK(tfp_skin_message(a, &m));
    for (uint32_t i = 0; i < 3; i++)
      for (unsigned r = 0; r < 3; r++)
        for (unsigned c = 0; c < 4; c++) {
          float v;
          memcpy(&v, m.matrices + i * TFP_SKIN_MATRIX + 4 * (r * 4 + c), 4);
          CHECK(v == worlds[some[i] * 16 + c * 4 + r]); /* exe+0x4f210e..0x4f215d: row r, column c = W[c][r] */
        }
    CHECK(m.indices[0] == 2 && m.indices[2] == 15); /* the indices are the game's */
    message(a, 0x55, some, 3, 1000);
    CHECK(tfp_skin_refill(a, (const uint8_t *)worlds, 15) == 0 && first(a, 0) == 1000.0f); /* a node past the unit's count: untouched */
    CHECK(tfp_skin_refill(a, NULL, 16) == 0 && tfp_skin_refill(NULL, (const uint8_t *)worlds, 16) == 0);
    message(c, 0x55, idx, 5, 0), memcpy(c + 0x20, &type, 4);
    CHECK(tfp_skin_refill(c, (const uint8_t *)worlds, 16) == 0); /* not a skin message */
    /* the common nodes of two messages (the diagnosis of round 74's unmatched patch) */
    const int32_t x[4] = {1, 3, 5, 9}, y[3] = {3, 9, 11};
    message(a, 0x55, x, 4, 0), message(b, 0x55, y, 3, 0);
    CHECK(tfp_skin_common(a, b) == 2 && tfp_skin_common(a, NULL) == 0);
  }
  { /* round 81: a queue of a message pool (exe+0x9e570: 0x30-byte queues, 16 to a 0x300-byte chunk, the chunks at pool+0x98,
     * the count at pool+0x94) found in the pool or not; a queue read or not (its +0x10 still the sentinel at +0x18) */
    static uint8_t pool[0x100], chunk0[0x300], chunk1[0x300], other[0x300];
    uint64_t p0 = (uint64_t)(uintptr_t)chunk0, p1 = (uint64_t)(uintptr_t)chunk1;
    const uint16_t count = 20;
    memcpy(pool + 0x98, &p0, 8), memcpy(pool + 0xa0, &p1, 8), memcpy(pool + 0x94, &count, 2);
    CHECK(tfp_skin_queue_in_pool(pool, chunk0 + 0x30 * 3) && tfp_skin_queue_in_pool(pool, chunk1 + 0x30 * 3));
    CHECK(!tfp_skin_queue_in_pool(pool, chunk1 + 0x30 * 4)); /* the 21st: past the count */
    CHECK(!tfp_skin_queue_in_pool(pool, chunk0 + 0x31) && !tfp_skin_queue_in_pool(pool, other) && !tfp_skin_queue_in_pool(NULL, chunk0));
    uint8_t *q = chunk0 + 0x30 * 2;
    uint64_t sentinel = (uint64_t)(uintptr_t)(q + 0x18), read_at = (uint64_t)(uintptr_t)a;
    memcpy(q + 0x10, &sentinel, 8);
    CHECK(!tfp_skin_queue_read(q));
    memcpy(q + 0x10, &read_at, 8);
    CHECK(tfp_skin_queue_read(q));
  }
  { /* round 81: the early refill. At the write the game's worlds and the reach's are kept as the reach's nodes relative to the
     * rig's node 7 (only the nodes the reach moved relative to it: a node the update only carried along with node 7 is not one);
     * the next frame's worker message of the same mesh is refilled with them on node 7 as it is then (an arm unit's nodes are
     * kept against the rig's node 7 too: the roots are given) */
    enum { N = 12 };
    static TfpGraftMatrix game[N], reach[N], now_root;
    for (unsigned i = 0; i < N; i++) {
      memset(&game[i], 0, sizeof game[i]);
      game[i].values[0] = game[i].values[5] = game[i].values[10] = game[i].values[15] = 1;
      game[i].values[12] = (float)i, game[i].values[13] = .5f, game[i].values[14] = -.25f * (float)i;
      reach[i] = game[i];
    }
    /* the update carried every node 2 cm along x with node 7 (the placement); the reach moved nodes 10 and 11 besides */
    for (unsigned i = 0; i < N; i++) reach[i].values[12] += .02f;
    reach[10].values[13] += .1f, reach[11].values[0] = 0, reach[11].values[1] = 1, reach[11].values[4] = -1, reach[11].values[5] = 0;
    static TfpSkinEarly e;
    CHECK(tfp_skin_early_keep(&e, (const uint8_t *)game, (const uint8_t *)reach, N, &game[7], &reach[7]) == 2 && e.nodes == N);
    CHECK(e.mask[10] && e.mask[11] && !e.mask[3] && !e.mask[7]);
    /* the next frame: node 7 turned 90 degrees about z and moved; a worker message of nodes 3, 10, 11 */
    now_root = reach[7];
    now_root.values[0] = 0, now_root.values[1] = 1, now_root.values[4] = -1, now_root.values[5] = 0, now_root.values[12] = 5, now_root.values[13] = 6;
    const int32_t three[3] = {3, 10, 11};
    message(a, 0x55, three, 3, 1000);
    CHECK(tfp_skin_early_refill(a, &e, &now_root) == 2);
    CHECK(tfp_skin_message(a, &m) && first(a, 0) == 1000.0f); /* node 3 (not the reach's) left as the game made it */
    for (unsigned k = 1; k < 3; k++) {
      const unsigned node = (unsigned)three[k];
      const TfpGraftMatrix rel = tfp_graft_relative(&reach[node], &reach[7]), want = tfp_graft_product(&rel, &now_root);
      for (unsigned r = 0; r < 3; r++)
        for (unsigned c = 0; c < 4; c++) {
          float v;
          memcpy(&v, m.matrices + k * TFP_SKIN_MATRIX + 4 * (r * 4 + c), 4);
          CHECK(fabsf(v - want.values[c * 4 + r]) < 1e-5f);
        }
    }
    const int32_t far[2] = {10, 12};
    message(a, 0x55, far, 2, 1000);
    CHECK(tfp_skin_early_refill(a, &e, &now_root) == 0 && first(a, 0) == 1000.0f); /* a node past the kept count: all left alone */
    e.nodes = 0;
    message(a, 0x55, three, 3, 1000);
    CHECK(tfp_skin_early_refill(a, &e, &now_root) == 0); /* nothing kept */
    CHECK(tfp_skin_early_keep(&e, (const uint8_t *)game, (const uint8_t *)game, N, &game[7], &game[7]) == 0); /* the reach moved nothing */
    CHECK(tfp_skin_early_keep(&e, (const uint8_t *)game, (const uint8_t *)reach, N, NULL, &reach[7]) == 0 && !e.nodes); /* no root */
  }
  test_carry_presentation();
  test_carry_dirty_vector();
  test_carry_anchor();
  test_carry_rig_mask();
  test_carry_producer_copies();
  test_carry_queue_plan();
  test_carry_native_pool();
  printf("skin patch and carry presentation: %u checks passed\n", checks);
  return 0;
}
