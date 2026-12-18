/* split layout - ratio sizing, handle geometry, drag, clamping. */
#include <gates/ui.h>
#include <gates/widget.h>
#include <gates/render.h>
#include "gates_test.h"

#include <string.h>

static const gates_text_backend_t *be;
static const gates_theme_t *theme;

#define W 200
#define H 100
#define HANDLE GATES_SPLIT_HANDLE_PX

static gates_tree_t *make_split(gates_split_dir_t dir, gates_i32 ratio,
                                gates_node_t *a, gates_node_t *b) {
    gates_tree_t *t = nullptr;
    GT_ASSERT_OK(gates_tree_create(&(gates_tree_desc_t){0}, &t));
    gates_node_t root = gates_tree_root(t);
    GT_ASSERT_OK(gates_layout_set_split(t, root, dir, ratio));
    GT_ASSERT_OK(gates_panel_create(t, root, a));
    GT_ASSERT_OK(gates_panel_create(t, root, b));
    GT_ASSERT_OK(gates_layout_run(t, (gates_size_t){ W, H }, be));
    return t;
}

static bool rect_eq(gates_rect_t r, gates_i32 x, gates_i32 y, gates_i32 w, gates_i32 h) {
    return r.x == x && r.y == y && r.w == w && r.h == h;
}

static void test_horizontal_exact(void) {
    gates_node_t a = GATES_NODE_NULL, b = GATES_NODE_NULL;
    gates_tree_t *t = make_split(GATES_SPLIT_HORIZONTAL, 500, &a, &b);
    gates_i32 total = W - HANDLE;      /* 194 */
    gates_i32 aw = total * 500 / 1000; /* 97 */

    GT_ASSERT(rect_eq(gates_node_layout_rect(t, a), 0, 0, aw, H));
    GT_ASSERT(rect_eq(gates_node_layout_rect(t, b), aw + HANDLE, 0, total - aw, H));
    /* Panes plus handle exactly fill the container, with no overlap. */
    GT_ASSERT(gates_node_layout_rect(t, a).w + HANDLE + gates_node_layout_rect(t, b).w == W);
    GT_ASSERT(gates_layout_validate(t, gates_tree_root(t)));

    gates_tree_destroy(t);
}

static void test_vertical_exact(void) {
    gates_node_t a = GATES_NODE_NULL, b = GATES_NODE_NULL;
    gates_tree_t *t = make_split(GATES_SPLIT_VERTICAL, 500, &a, &b);
    gates_i32 total = H - HANDLE;      /* 94 */
    gates_i32 ah = total * 500 / 1000; /* 47 */

    GT_ASSERT(rect_eq(gates_node_layout_rect(t, a), 0, 0, W, ah));
    GT_ASSERT(rect_eq(gates_node_layout_rect(t, b), 0, ah + HANDLE, W, total - ah));
    GT_ASSERT(gates_node_layout_rect(t, a).h + HANDLE + gates_node_layout_rect(t, b).h == H);
    GT_ASSERT(gates_layout_validate(t, gates_tree_root(t)));

    gates_tree_destroy(t);
}

static void test_ratio_and_min_clamp(void) {
    gates_node_t a = GATES_NODE_NULL, b = GATES_NODE_NULL;
    gates_tree_t *t = make_split(GATES_SPLIT_HORIZONTAL, 250, &a, &b);
    gates_i32 total = W - HANDLE;
    GT_ASSERT(gates_node_layout_rect(t, a).w == total * 250 / 1000); /* 48 */

    /* A tiny ratio still leaves the minimum pane width. */
    GT_ASSERT_OK(gates_layout_set_split(t, gates_tree_root(t), GATES_SPLIT_HORIZONTAL, 1));
    GT_ASSERT_OK(gates_layout_run(t, (gates_size_t){ W, H }, be));
    GT_ASSERT(gates_node_layout_rect(t, a).w == GATES_SPLIT_MIN_PANE_PX);
    GT_ASSERT(gates_node_layout_rect(t, b).w == total - GATES_SPLIT_MIN_PANE_PX);

    /* And symmetrically at the other end. */
    GT_ASSERT_OK(gates_layout_set_split(t, gates_tree_root(t), GATES_SPLIT_HORIZONTAL, 999));
    GT_ASSERT_OK(gates_layout_run(t, (gates_size_t){ W, H }, be));
    GT_ASSERT(gates_node_layout_rect(t, b).w == GATES_SPLIT_MIN_PANE_PX);

    /* Out-of-range ratios are rejected outright. */
    GT_ASSERT_ERR(gates_layout_set_split(t, gates_tree_root(t), GATES_SPLIT_HORIZONTAL, 0));
    GT_ASSERT_ERR(gates_layout_set_split(t, gates_tree_root(t), GATES_SPLIT_HORIZONTAL, 1000));

    gates_tree_destroy(t);
}

static void test_validator_requires_two_panes(void) {
    gates_tree_t *t = nullptr;
    GT_ASSERT_OK(gates_tree_create(&(gates_tree_desc_t){0}, &t));
    gates_node_t root = gates_tree_root(t);
    GT_ASSERT_OK(gates_layout_set_split(t, root, GATES_SPLIT_HORIZONTAL, 500));

    gates_node_t a = GATES_NODE_NULL, b = GATES_NODE_NULL, c = GATES_NODE_NULL;
    GT_ASSERT_OK(gates_panel_create(t, root, &a));
    GT_ASSERT_OK(gates_layout_run(t, (gates_size_t){ W, H }, be));
    GT_ASSERT(!gates_layout_validate(t, root)); /* one pane: invalid */

    GT_ASSERT_OK(gates_panel_create(t, root, &b));
    GT_ASSERT_OK(gates_layout_run(t, (gates_size_t){ W, H }, be));
    GT_ASSERT(gates_layout_validate(t, root));  /* two panes: valid */

    GT_ASSERT_OK(gates_panel_create(t, root, &c));
    GT_ASSERT_OK(gates_layout_run(t, (gates_size_t){ W, H }, be));
    GT_ASSERT(!gates_layout_validate(t, root)); /* three panes: invalid */
    /* The extra child is parked empty rather than left with a stale rect. */
    GT_ASSERT(gates_rect_is_empty(gates_node_layout_rect(t, c)));

    gates_tree_destroy(t);
}

static void test_handle_drag(void) {
    gates_node_t a = GATES_NODE_NULL, b = GATES_NODE_NULL;
    gates_tree_t *t = make_split(GATES_SPLIT_HORIZONTAL, 500, &a, &b);
    gates_node_t root = gates_tree_root(t);
    gates_i32 total = W - HANDLE;
    gates_i32 aw0 = gates_node_layout_rect(t, a).w; /* 97 */

    /* The handle sits between the panes and belongs to the container. */
    GT_ASSERT(gates_node_eq(gates_hit_test(t, (gates_point_t){ aw0 + 2, 50 }), root));

    gates_pointer_event_t down = { .action = GATES_POINTER_DOWN, .button = GATES_BUTTON_LEFT,
                                   .pos = { aw0 + 2, 50 } };
    (void)gates_input_pointer(t, &down);
    gates_pointer_event_t move = { .action = GATES_POINTER_MOVE, .pos = { aw0 + 42, 50 } };
    (void)gates_input_pointer(t, &move);
    GT_ASSERT((gates_tree_dirty(t) & GATES_TREE_DIRTY_LAYOUT) != 0);
    GT_ASSERT_OK(gates_layout_run(t, (gates_size_t){ W, H }, be));
    /* Pane A grew by the drag delta (within per-mille rounding). */
    gates_i32 aw1 = gates_node_layout_rect(t, a).w;
    GT_ASSERT(aw1 >= aw0 + 39 && aw1 <= aw0 + 40);
    GT_ASSERT(aw1 + HANDLE + gates_node_layout_rect(t, b).w == W);

    /* Dragging far left clamps at the minimum pane. */
    gates_pointer_event_t far_left = { .action = GATES_POINTER_MOVE, .pos = { -900, 50 } };
    (void)gates_input_pointer(t, &far_left);
    GT_ASSERT_OK(gates_layout_run(t, (gates_size_t){ W, H }, be));
    GT_ASSERT(gates_node_layout_rect(t, a).w == GATES_SPLIT_MIN_PANE_PX);

    /* Far right clamps the other pane. */
    gates_pointer_event_t far_right = { .action = GATES_POINTER_MOVE, .pos = { 900, 50 } };
    (void)gates_input_pointer(t, &far_right);
    GT_ASSERT_OK(gates_layout_run(t, (gates_size_t){ W, H }, be));
    GT_ASSERT(gates_node_layout_rect(t, b).w == GATES_SPLIT_MIN_PANE_PX);
    GT_ASSERT(gates_node_layout_rect(t, a).w == total - GATES_SPLIT_MIN_PANE_PX);

    /* Release ends the drag: later moves leave the ratio alone. */
    gates_pointer_event_t up = { .action = GATES_POINTER_UP, .button = GATES_BUTTON_LEFT,
                                 .pos = { 900, 50 } };
    (void)gates_input_pointer(t, &up);
    gates_i32 ratio = gates_layout_split_ratio(t, root);
    gates_pointer_event_t after = { .action = GATES_POINTER_MOVE, .pos = { 20, 50 } };
    (void)gates_input_pointer(t, &after);
    GT_ASSERT(gates_layout_split_ratio(t, root) == ratio);

    gates_tree_destroy(t);
}

static void test_drag_owns_the_event_stream(void) {
    /* While the handle is being dragged, widgets must not take hover/press. */
    gates_tree_t *t = nullptr;
    GT_ASSERT_OK(gates_tree_create(&(gates_tree_desc_t){0}, &t));
    gates_node_t root = gates_tree_root(t);
    GT_ASSERT_OK(gates_layout_set_split(t, root, GATES_SPLIT_HORIZONTAL, 500));
    gates_node_t left = GATES_NODE_NULL, right = GATES_NODE_NULL;
    GT_ASSERT_OK(gates_panel_create(t, root, &left));
    GT_ASSERT_OK(gates_panel_create(t, root, &right));
    GT_ASSERT_OK(gates_layout_set(t, right, GATES_LAYOUT_KIND_COLUMN));
    gates_node_t btn = GATES_NODE_NULL;
    GT_ASSERT_OK(gates_button_create(t, right, GATES_STR("B"), nullptr, nullptr, &btn));
    GT_ASSERT_OK(gates_layout_run(t, (gates_size_t){ W, H }, be));

    gates_i32 aw = gates_node_layout_rect(t, left).w;
    gates_rect_t br = gates_node_layout_rect(t, btn);

    gates_pointer_event_t down = { .action = GATES_POINTER_DOWN, .button = GATES_BUTTON_LEFT,
                                   .pos = { aw + 2, 50 } };
    (void)gates_input_pointer(t, &down);
    gates_pointer_event_t over_btn = { .action = GATES_POINTER_MOVE,
                                       .pos = { br.x + 2, br.y + 2 } };
    (void)gates_input_pointer(t, &over_btn);
    GT_ASSERT(!gates_widget_hovered(t, btn));
    GT_ASSERT(!gates_widget_pressed(t, btn));

    /* After release the button behaves normally again. */
    gates_pointer_event_t up = { .action = GATES_POINTER_UP, .button = GATES_BUTTON_LEFT,
                                 .pos = { br.x + 2, br.y + 2 } };
    (void)gates_input_pointer(t, &up);
    GT_ASSERT_OK(gates_layout_run(t, (gates_size_t){ W, H }, be));
    br = gates_node_layout_rect(t, btn);
    gates_pointer_event_t hover = { .action = GATES_POINTER_MOVE,
                                    .pos = { br.x + 2, br.y + 2 } };
    (void)gates_input_pointer(t, &hover);
    GT_ASSERT(gates_widget_hovered(t, btn));

    gates_tree_destroy(t);
}

static bool color_eq(gates_color_t a, gates_color_t b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

static void test_paint_emits_handle(void) {
    gates_node_t a = GATES_NODE_NULL, b = GATES_NODE_NULL;
    gates_tree_t *t = make_split(GATES_SPLIT_HORIZONTAL, 500, &a, &b);
    gates_draw_list_t dl;
    GT_ASSERT_OK(gates_draw_list_init(&dl, (gates_allocator_t){0}, 0));
    GT_ASSERT_OK(gates_paint_tree(t, &dl, theme, be));

    /* Last three commands are track fill, 1px divider, and centered 2px grip;
     * no outer 4-sided border is emitted for the handle. */
    gates_u32 n = gates_draw_list_len(&dl);
    GT_ASSERT(n >= 5);
    const gates_draw_cmd_t *grip = gates_draw_list_at(&dl, n - 1);
    const gates_draw_cmd_t *line = gates_draw_list_at(&dl, n - 2);
    const gates_draw_cmd_t *track = gates_draw_list_at(&dl, n - 3);
    gates_i32 hx = gates_node_layout_rect(t, a).w;
    GT_ASSERT(track->kind == GATES_DRAW_RECT && line->kind == GATES_DRAW_RECT &&
              grip->kind == GATES_DRAW_RECT);
    GT_ASSERT(track->rect.x == hx && track->rect.y == 0 && track->rect.w == HANDLE && track->rect.h == H);
    GT_ASSERT(color_eq(track->color, gates_theme_color(theme, GATES_COLOR_PANEL_BG)));
    GT_ASSERT(line->rect.x == hx + (HANDLE - 1) / 2 && line->rect.y == 0 &&
              line->rect.w == 1 && line->rect.h == H);
    GT_ASSERT(color_eq(line->color, gates_theme_color(theme, GATES_COLOR_CONTROL_BORDER)));
    GT_ASSERT(grip->rect.x == hx + (HANDLE - 2) / 2 && grip->rect.w == 2 && grip->rect.h == 28);
    GT_ASSERT(grip->rect.y == (H - 28) / 2);
    GT_ASSERT(color_eq(grip->color, gates_theme_color(theme, GATES_COLOR_CONTROL_BORDER)));

    int pushes = 0, pops = 0, borders = 0;
    for (gates_u32 i = 0; i < n; i++) {
        gates_draw_kind_t k = gates_draw_list_at(&dl, i)->kind;
        if (k == GATES_DRAW_CLIP_PUSH) pushes++;
        if (k == GATES_DRAW_CLIP_POP) pops++;
        if (k == GATES_DRAW_BORDER) borders++;
    }
    GT_ASSERT(pushes == 2 && pops == 2 && borders == 0);
    GT_ASSERT(gates_draw_list_balanced(&dl));

    gates_draw_list_deinit(&dl);
    gates_tree_destroy(t);
}

static void test_pane_clip_no_bleed(void) {
    gates_tree_t *t = nullptr;
    GT_ASSERT_OK(gates_tree_create(&(gates_tree_desc_t){0}, &t));
    gates_node_t root = gates_tree_root(t);
    GT_ASSERT_OK(gates_layout_set_split(t, root, GATES_SPLIT_HORIZONTAL, 500));

    gates_node_t left = GATES_NODE_NULL, right = GATES_NODE_NULL;
    GT_ASSERT_OK(gates_panel_create(t, root, &left));
    GT_ASSERT_OK(gates_layout_set(t, left, GATES_LAYOUT_KIND_ABSOLUTE));
    GT_ASSERT_OK(gates_panel_create(t, root, &right));
    GT_ASSERT_OK(gates_layout_set(t, right, GATES_LAYOUT_KIND_COLUMN));

    /* Wide label (30 chars = 240px) overflows the 97px left pane. */
    gates_node_t lbl = GATES_NODE_NULL, btn = GATES_NODE_NULL;
    GT_ASSERT_OK(gates_label_create(t, left, GATES_STR("XXXXXXXXXXXXXXXXXXXXXXXXXXXXXX"), &lbl));
    GT_ASSERT_OK(gates_layout_set_abs_rect(t, lbl, (gates_rect_t){ 0, 10, 240, 20 }));
    GT_ASSERT_OK(gates_button_create(t, right, GATES_STR("OK"), nullptr, nullptr, &btn));
    GT_ASSERT_OK(gates_layout_run(t, (gates_size_t){ W, H }, be));

    gates_draw_list_t dl;
    GT_ASSERT_OK(gates_draw_list_init(&dl, (gates_allocator_t){0}, 0));
    GT_ASSERT_OK(gates_paint_tree(t, &dl, theme, be));

    static gates_u32 pix[H][W];
    memset(pix, 0, sizeof pix);
    GT_ASSERT_OK(gates_render_soft(&dl, (gates_pixels_t){ .ptr = pix, .w = W, .h = H,
                                                          .stride_bytes = W * 4 }, be));

    gates_i32 hx = gates_node_layout_rect(t, left).w;
    gates_color_t bg = gates_theme_color(theme, GATES_COLOR_PANEL_BG);
    gates_color_t border = gates_theme_color(theme, GATES_COLOR_CONTROL_BORDER);
    gates_i32 grip_y0 = (H - 28) / 2;
    gates_i32 grip_y1 = grip_y0 + 28;
    for (int y = 0; y < H; y++) {
        for (int dx = 0; dx < HANDLE; dx++) {
            gates_color_t px = gates_pixel_unpack(pix[y][hx + dx]);
            gates_color_t want = bg;
            if (dx == (HANDLE - 1) / 2) {
                want = border;
            } else if (dx == (HANDLE - 2) / 2 + 1 && y >= grip_y0 && y < grip_y1) {
                want = border;
            }
            GT_ASSERT(color_eq(px, want));
        }
    }

    gates_draw_list_deinit(&dl);
    gates_tree_destroy(t);
}

static void test_handle_hover_and_drag_highlight(void) {
    gates_node_t a = GATES_NODE_NULL, b = GATES_NODE_NULL;
    gates_tree_t *t = make_split(GATES_SPLIT_VERTICAL, 500, &a, &b);
    gates_node_t root = gates_tree_root(t);
    gates_i32 hy = gates_node_layout_rect(t, a).h;

    /* Move pointer onto the horizontal handle -> highlights in ACCENT. */
    gates_pointer_event_t over = { .action = GATES_POINTER_MOVE, .pos = { 50, hy + 2 } };
    (void)gates_input_pointer(t, &over);
    gates_draw_list_t dl;
    GT_ASSERT_OK(gates_draw_list_init(&dl, (gates_allocator_t){0}, 0));
    GT_ASSERT_OK(gates_paint_tree(t, &dl, theme, be));
    const gates_draw_cmd_t *grip = gates_draw_list_at(&dl, gates_draw_list_len(&dl) - 1);
    const gates_draw_cmd_t *line = gates_draw_list_at(&dl, gates_draw_list_len(&dl) - 2);
    GT_ASSERT(color_eq(line->color, gates_theme_color(theme, GATES_COLOR_ACCENT)));
    GT_ASSERT(color_eq(grip->color, gates_theme_color(theme, GATES_COLOR_ACCENT)));

    /* High contrast uses FOCUS_RING instead of ACCENT when hot. */
    gates_theme_t hc;
    gates_theme_high_contrast(nullptr, &hc);
    gates_draw_list_reset(&dl);
    GT_ASSERT_OK(gates_paint_tree(t, &dl, &hc, be));
    grip = gates_draw_list_at(&dl, gates_draw_list_len(&dl) - 1);
    GT_ASSERT(color_eq(grip->color, gates_theme_color(&hc, GATES_COLOR_FOCUS_RING)));

    /* Move off the handle -> returns to CONTROL_BORDER. */
    gates_pointer_event_t away = { .action = GATES_POINTER_MOVE, .pos = { 50, 5 } };
    (void)gates_input_pointer(t, &away);
    gates_draw_list_reset(&dl);
    GT_ASSERT_OK(gates_paint_tree(t, &dl, theme, be));
    grip = gates_draw_list_at(&dl, gates_draw_list_len(&dl) - 1);
    GT_ASSERT(color_eq(grip->color, gates_theme_color(theme, GATES_COLOR_CONTROL_BORDER)));

    /* Active drag keeps highlight even when pointer moves off the handle. */
    gates_pointer_event_t down = { .action = GATES_POINTER_DOWN, .button = GATES_BUTTON_LEFT,
                                   .pos = { 50, hy + 2 } };
    (void)gates_input_pointer(t, &down);
    gates_pointer_event_t drag = { .action = GATES_POINTER_MOVE, .pos = { 50, hy + 12 } };
    (void)gates_input_pointer(t, &drag);
    GT_ASSERT_OK(gates_layout_run(t, (gates_size_t){ W, H }, be));
    gates_draw_list_reset(&dl);
    GT_ASSERT_OK(gates_paint_tree(t, &dl, theme, be));
    grip = gates_draw_list_at(&dl, gates_draw_list_len(&dl) - 1);
    GT_ASSERT(color_eq(grip->color, gates_theme_color(theme, GATES_COLOR_ACCENT)));

    gates_pointer_event_t up = { .action = GATES_POINTER_UP, .button = GATES_BUTTON_LEFT,
                                 .pos = { 50, hy + 12 } };
    (void)gates_input_pointer(t, &up);
    (void)gates_layout_run(t, (gates_size_t){ W, H }, be);
    (void)root;

    gates_draw_list_deinit(&dl);
    gates_tree_destroy(t);
}

int main(void) {
    be = gates_text_backend_builtin();
    theme = gates_theme_light();
    test_horizontal_exact();
    test_vertical_exact();
    test_ratio_and_min_clamp();
    test_validator_requires_two_panes();
    test_handle_drag();
    test_drag_owns_the_event_stream();
    test_paint_emits_handle();
    test_pane_clip_no_bleed();
    test_handle_hover_and_drag_highlight();
    return gt_report("test_split");
}
