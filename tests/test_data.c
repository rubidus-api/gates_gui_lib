/* data controls (0.6.0) - cell kinds (check, progress, icon
 * and text), custom cell painting, in-place editing through the model's
 * set_cell (F2, double click, Enter, Escape, focus leaving), check toggles,
 * CELL_EDITED, refusals, and edits across scrolling and model changes. */
#include <gates/ui.h>
#include <gates/widget.h>
#include <gates/event.h>
#include <gates/view.h>
#include <gates/image.h>
#include <gates/access.h>
#include <gates/overlay.h>
#include <gates/state.h>
#include <gates/command.h>
#include <gates/propgrid.h>
#include <gates/inputs.h>
#include <gates/timer.h>
#include <gates/clipboard.h>
#include "gates_test.h"
#include <proven/heap.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const gates_text_backend_t *be;
static const gates_theme_t *theme;
#define VW 640
#define VH 300

enum { C_NAME = 1, C_DONE, C_PROG, C_FILE, C_NOTE, C_OWN };

/* -- the model: rows 1..n, each with a name, a done mark, progress, an icon, a file -- */

typedef struct row_t {
    char name[32];
    bool done;
    gates_u32 pm;
    char file[32];
} row_t;

typedef struct model_t {
    row_t rows[64];
    gates_item_id_t ids[64];
    gates_u64 n;
    gates_image_id_t icon;
    int sets;
    gates_err_t refuse;          /* set_cell answers this when not OK */
    gates_item_id_t last_id;
    gates_column_id_t last_col;
    char last_text[32];
    bool last_checked;
    bool remove_on_set;          /* set_cell also removes the last row (the model may change) */
    bool selected[64];           /* multi-select: the program's own selection */
} model_t;

static row_t *row_of(model_t *m, gates_item_id_t id) {
    for (gates_u64 i = 0; i < m->n; i++) {
        if (m->ids[i] == id) return &m->rows[i];
    }
    return nullptr;
}

static gates_u64 m_count(void *u) { return ((model_t *)u)->n; }
static gates_item_id_t m_id_at(void *u, gates_u64 row) {
    model_t *m = u;
    return row < m->n ? m->ids[row] : 0;
}
static bool m_index_of(void *u, gates_item_id_t id, gates_u64 *row) {
    model_t *m = u;
    for (gates_u64 i = 0; i < m->n; i++) {
        if (m->ids[i] == id) { *row = i; return true; }
    }
    return false;
}

static gates_err_t m_cell(void *u, gates_item_id_t id, gates_column_id_t col, gates_cell_t *out) {
    model_t *m = u;
    row_t *r = row_of(m, id);
    if (r == nullptr) return PROVEN_ERR_INVALID_ARG;
    switch (col) {
    case C_NAME: out->text = (gates_str_t){ (const gates_u8 *)r->name, strlen(r->name) }; break;
    case C_DONE:
        out->checked = r->done;
        if (r->done) out->text = GATES_STR("yes");
        break;
    case C_PROG: out->permille = r->pm; out->text = GATES_STR("pct"); break;
    case C_FILE:
        out->icon = m->icon;
        out->text = (gates_str_t){ (const gates_u8 *)r->file, strlen(r->file) };
        break;
    default: out->text = GATES_STR("note"); break;
    }
    return GATES_OK;
}

static gates_err_t m_set_cell(void *u, gates_item_id_t id, gates_column_id_t col, const gates_cell_t *v) {
    model_t *m = u;
    m->sets++;
    m->last_id = id;
    m->last_col = col;
    m->last_checked = v->checked;
    size_t n = v->text.size < sizeof m->last_text - 1 ? v->text.size : sizeof m->last_text - 1;
    memcpy(m->last_text, v->text.ptr != nullptr ? (const char *)v->text.ptr : "", n);
    m->last_text[n] = 0;
    if (!gates_is_ok(m->refuse)) return m->refuse;
    row_t *r = row_of(m, id);
    if (r == nullptr) return PROVEN_ERR_INVALID_ARG;
    if (col == C_NAME) memcpy(r->name, m->last_text, n + 1);
    if (col == C_FILE) memcpy(r->file, m->last_text, n + 1);
    if (col == C_DONE) r->done = v->checked;
    if (m->remove_on_set && m->n > 0) m->n--;
    return GATES_OK;
}

static void fill(model_t *m, gates_u64 n) {
    memset(m, 0, sizeof *m);
    m->n = n;
    for (gates_u64 i = 0; i < n; i++) {
        m->ids[i] = 100 + i;
        snprintf(m->rows[i].name, sizeof m->rows[i].name, "row%llu", (unsigned long long)i);
        snprintf(m->rows[i].file, sizeof m->rows[i].file, "f%llu.txt", (unsigned long long)i);
        m->rows[i].done = (i % 2) == 1;
        m->rows[i].pm = (gates_u32)(i * 250);
    }
}

static gates_u64 m_next_sel(void *u, gates_u64 row) {
    model_t *m = u;
    for (gates_u64 r = row; r < m->n; r++) {
        if (m->selected[r]) return r;
    }
    return GATES_ROW_NONE;
}

static gates_rows_model_t bind(model_t *m, bool writable) {
    return (gates_rows_model_t){ .user = m, .count = m_count, .id_at = m_id_at, .index_of = m_index_of,
                                 .cell = m_cell, .set_cell = writable ? m_set_cell : nullptr };
}

/* -- a custom painted column --------------------------------------------------------------- */

typedef struct own_t {
    int calls;
    gates_item_id_t ids[64];
    gates_rect_t rects[64];
    bool selected[64];
    gates_err_t fail;
} own_t;

static gates_err_t own_paint(void *user, const gates_cell_paint_t *p) {
    own_t *o = user;
    if (o->calls < 64) {
        o->ids[o->calls] = p->id;
        o->rects[o->calls] = p->rect;
        o->selected[o->calls] = p->selected;
    }
    o->calls++;
    if (!gates_is_ok(o->fail)) return o->fail;
    return gates_draw_rect(p->dl, (gates_rect_t){ p->rect.x + 1, p->rect.y + 1, 5, 5 }, GATES_RGBA(1, 2, 3, 255));
}

/* -- the app ----------------------------------------------------------------------------- */

typedef struct rec_t {
    gates_event_kind_t kind[32];
    gates_u64 item[32];
    gates_u32 result[32];
    gates_u64 anchor[32];
    int n;
} rec_t;

static void record(gates_tree_t *tree, const gates_event_t *ev, void *user) {
    (void)tree;
    rec_t *r = user;
    if (r->n < 32) {
        r->kind[r->n] = ev->kind;
        r->item[r->n] = ev->item;
        r->result[r->n] = ev->result;
        r->anchor[r->n] = ev->anchor;
        r->n++;
    }
}

static int count_kind(const rec_t *r, gates_event_kind_t k) {
    int n = 0;
    for (int i = 0; i < r->n; i++) n += r->kind[i] == k;
    return n;
}

typedef struct app_t {
    gates_tree_t *t;
    gates_node_t view, after;
    model_t m;
    own_t own;
    rec_t rec, bubbled;
} app_t;

static void bubble(gates_tree_t *tree, const gates_event_t *ev, void *user) {
    record(tree, ev, user);
}

static void layout(gates_tree_t *t) {
    GT_ASSERT_OK(gates_layout_run(t, (gates_size_t){ VW, VH }, be));
}

static gates_column_desc_t cols[6];
static bool nav;                 /* make_app: cell_navigation (0.16.0) */
static gates_u64 fake_now(void *ctx);
static void fake_changed(void *ctx);

static void make_cols(own_t *own) {
    gates_column_desc_t c[6] = {
        { .id = C_NAME, .label = GATES_STR_INIT("Name"), .width = 100, .editable = true },
        { .id = C_DONE, .label = GATES_STR_INIT("Done"), .width = 60, .kind = GATES_CELL_CHECK, .editable = true },
        { .id = C_PROG, .label = GATES_STR_INIT("Progress"), .width = 120, .kind = GATES_CELL_PROGRESS },
        { .id = C_FILE, .label = GATES_STR_INIT("File"), .width = 120, .kind = GATES_CELL_ICON_TEXT, .editable = true },
        { .id = C_NOTE, .label = GATES_STR_INIT("Note"), .width = 80 },
        { .id = C_OWN, .label = GATES_STR_INIT("Own"), .width = 60, .paint = own_paint, .paint_user = own },
    };
    memcpy(cols, c, sizeof c);
}

static void make_app(app_t *a, gates_u64 rows, bool writable) {
    memset(a, 0, sizeof *a);
    make_cols(&a->own);
    GT_ASSERT_OK(gates_tree_create(&(gates_tree_desc_t){0}, &a->t));
    gates_node_t root = gates_tree_root(a->t);
    GT_ASSERT_OK(gates_layout_set(a->t, root, GATES_LAYOUT_KIND_COLUMN));
    gates_view_desc_t d = { .columns = cols, .column_count = 6, .header = true, .cell_navigation = nav };
    GT_ASSERT_OK(gates_view_create(a->t, root, &d, &a->view));
    GT_ASSERT_OK(gates_layout_set_child_grow(a->t, a->view, 1));
    GT_ASSERT_OK(gates_button_create(a->t, root, GATES_STR("after"), nullptr, nullptr, &a->after));
    GT_ASSERT_OK(gates_widget_set_handler(a->t, a->view, record, &a->rec));
    GT_ASSERT_OK(gates_node_set_bubble_handler(a->t, root, bubble, &a->bubbled));
    fill(&a->m, rows);
    gates_rows_model_t mb = bind(&a->m, writable);
    GT_ASSERT_OK(gates_view_set_model(a->t, a->view, &mb));
    layout(a->t);
}

static void free_app(app_t *a) {
    gates_tree_destroy(a->t);
}

static bool key(gates_tree_t *t, gates_key_t k) {
    gates_key_event_t e = { .key = k, .down = true };
    bool r = gates_input_key(t, &e);
    e.down = false;
    (void)gates_input_key(t, &e);
    return r;
}

static void type(gates_tree_t *t, const char *s) {
    for (; *s; s++) (void)gates_input_char(t, (gates_u32)(unsigned char)*s);
}

static void pointer(gates_tree_t *t, gates_pointer_action_t act, gates_point_t p, gates_u32 clicks) {
    gates_pointer_event_t e = { .action = act, .button = GATES_BUTTON_LEFT, .pos = p, .clicks = clicks };
    (void)gates_input_pointer(t, &e);
}

static void click(gates_tree_t *t, gates_point_t p, gates_u32 clicks) {
    pointer(t, GATES_POINTER_DOWN, p, clicks);
    pointer(t, GATES_POINTER_UP, p, clicks);
}

static void dispatch(app_t *a) {
    (void)gates_tree_dispatch_events(a->t, 0);
}

/* The rect of row `row`'s cell in column position c (after layout). */
static gates_rect_t cell_rect(app_t *a, gates_u64 row, gates_u32 c) {
    gates_rect_t r = gates_view_part_rect(a->t, a->view, GATES_VIEW_PART_ROW, row);
    gates_rect_t h = gates_view_part_rect(a->t, a->view, GATES_VIEW_PART_HEADER, c);
    return (gates_rect_t){ h.x, r.y, h.w, r.h };
}

static gates_point_t at(gates_rect_t r, gates_i32 dx) {
    return (gates_point_t){ r.x + dx, r.y + r.h / 2 };
}

static bool focused(app_t *a, gates_node_t n) {
    return gates_node_eq(gates_tree_focus(a->t), n);
}

static bool str_is(gates_str_t s, const char *z) {
    return s.size == strlen(z) && (s.size == 0 || memcmp(s.ptr, z, s.size) == 0);
}

/* -- creation ---------------------------------------------------------------------------- */

static void test_creation(void) {
    gates_tree_t *t = nullptr;
    GT_ASSERT_OK(gates_tree_create(&(gates_tree_desc_t){0}, &t));
    gates_node_t root = gates_tree_root(t), v = GATES_NODE_NULL;
    gates_column_desc_t bad[] = { { .id = 1, .kind = GATES_CELL_PROGRESS, .editable = true } };
    GT_ASSERT(gates_view_create(t, root, &(gates_view_desc_t){ .columns = bad, .column_count = 1 }, &v) ==
              PROVEN_ERR_INVALID_ARG);
    bad[0] = (gates_column_desc_t){ .id = 1, .kind = (gates_cell_kind_t)9 };
    GT_ASSERT(gates_view_create(t, root, &(gates_view_desc_t){ .columns = bad, .column_count = 1 }, &v) ==
              PROVEN_ERR_INVALID_ARG);
    GT_ASSERT(gates_node_eq(v, GATES_NODE_NULL));
    /* No editable text column: no editor. A check column alone needs none. */
    gates_column_desc_t checks[] = { { .id = 1, .kind = GATES_CELL_CHECK, .editable = true },
                                     { .id = 2, .editable = false } };
    GT_ASSERT_OK(gates_view_create(t, root, &(gates_view_desc_t){ .columns = checks, .column_count = 2 }, &v));
    GT_ASSERT(gates_node_eq(gates_view_editor(t, v), GATES_NODE_NULL));
    GT_ASSERT(gates_node_child_count(t, v) == 0);
    GT_ASSERT(gates_view_edit(t, v, 1, 2) == PROVEN_ERR_INVALID_ARG);
    GT_ASSERT(!gates_view_editing(t, v, nullptr, nullptr));
    GT_ASSERT_OK(gates_view_end_edit(t, v, true)); /* nothing open */
    /* An editable text column: one hidden text box child. */
    gates_column_desc_t text[] = { { .id = 1, .editable = true } };
    GT_ASSERT_OK(gates_view_create(t, root, &(gates_view_desc_t){ .columns = text, .column_count = 1 }, &v));
    gates_node_t ed = gates_view_editor(t, v);
    GT_ASSERT(gates_node_kind(t, ed) == GATES_NODE_TEXTBOX);
    GT_ASSERT(gates_node_hidden(t, ed));
    GT_ASSERT(gates_node_eq(gates_node_parent(t, ed), v));
    /* Not a view, or a list: nothing. */
    GT_ASSERT(gates_node_eq(gates_view_editor(t, root), GATES_NODE_NULL));
    GT_ASSERT(gates_view_end_edit(t, root, true) == PROVEN_ERR_INVALID_ARG);
    GT_ASSERT(gates_view_edit(t, root, 1, 1) == PROVEN_ERR_INVALID_ARG);
    gates_item_id_t id = 9;
    gates_column_id_t col = 9;
    GT_ASSERT(!gates_view_editing(t, root, &id, &col));
    GT_ASSERT(id == 0 && col == 0);
    gates_tree_destroy(t);
}

/* -- painting ----------------------------------------------------------------------------- */

static const gates_draw_cmd_t *find_rect(const gates_draw_list_t *dl, gates_draw_kind_t kind, gates_rect_t r) {
    for (gates_u32 i = 0; i < dl->len; i++) {
        const gates_draw_cmd_t *c = gates_draw_list_at(dl, i);
        if (c->kind == kind && c->rect.x == r.x && c->rect.y == r.y && c->rect.w == r.w && c->rect.h == r.h) return c;
    }
    return nullptr;
}

static const gates_draw_cmd_t *find_text(const gates_draw_list_t *dl, const char *s, gates_i32 min_y) {
    for (gates_u32 i = 0; i < dl->len; i++) {
        const gates_draw_cmd_t *c = gates_draw_list_at(dl, i);
        if (c->kind != GATES_DRAW_TEXT || c->rect.y < min_y) continue;
        gates_str_t t = gates_draw_cmd_text(dl, c);
        if (t.size == strlen(s) && memcmp(t.ptr, s, t.size) == 0) return c;
    }
    return nullptr;
}

static void test_paint_kinds(void) {
    app_t a;
    make_app(&a, 6, true);
    gates_u8 px[4 * 4] = {0};
    GT_ASSERT_OK(gates_image_add_rgba(a.t, 2, 2, px, 0, &a.m.icon));
    a.m.rows[1].pm = 500;
    a.m.rows[2].pm = 4000; /* shown full */
    GT_ASSERT_OK(gates_view_set_selected(a.t, a.view, 101));
    gates_draw_list_t dl;
    GT_ASSERT_OK(gates_draw_list_init(&dl, (gates_allocator_t){0}, 0));
    GT_ASSERT_OK(gates_paint_tree(a.t, &dl, theme, be));
    gates_color_t sel_bg = gates_theme_color(theme, GATES_COLOR_ACCENT); /* marks: ACCENT (0.17.0) */

    /* Check: a box in every row, a mark only where done (rows 1, 3, 5). */
    for (gates_u64 r = 0; r < 6; r++) {
        gates_rect_t c = cell_rect(&a, r, 1);
        gates_rect_t box = { c.x + 4, c.y + (c.h - 12) / 2, 12, 12 };
        GT_ASSERT(find_rect(&dl, GATES_DRAW_BORDER, box) != nullptr);
        const gates_draw_cmd_t *mark = find_rect(&dl, GATES_DRAW_RECT, (gates_rect_t){ box.x + 3, box.y + 3, 6, 6 });
        GT_ASSERT((mark != nullptr) == ((r % 2) == 1));
        if (mark != nullptr) GT_ASSERT(mark->color.r == sel_bg.r && mark->color.b == sel_bg.b);
        const gates_draw_cmd_t *yes = find_text(&dl, "yes", c.y);
        if ((r % 2) == 1) GT_ASSERT(yes != nullptr && yes->rect.x == box.x + 12 + 6); /* any text after the box */
    }
    /* Progress: the bar, filled by permille, the text right of it. */
    gates_size_t tw = be->measure(be->ctx, 0, GATES_STR("pct"));
    for (gates_u64 r = 0; r < 3; r++) {
        gates_rect_t c = cell_rect(&a, r, 2);
        gates_i32 bw = c.w - 8 - (tw.w + 4);
        gates_rect_t bar = { c.x + 4, c.y + 6, bw, c.h - 12 };
        GT_ASSERT(find_rect(&dl, GATES_DRAW_BORDER, bar) != nullptr);
        gates_i32 fw = r == 0 ? 0 : r == 1 ? (bar.w - 2) / 2 : bar.w - 2;
        const gates_draw_cmd_t *f = find_rect(&dl, GATES_DRAW_RECT, (gates_rect_t){ bar.x + 1, bar.y + 1, fw, bar.h - 2 });
        GT_ASSERT((f != nullptr) == (fw > 0));
        if (f != nullptr) GT_ASSERT(f->color.r == sel_bg.r && f->color.g == sel_bg.g && f->color.b == sel_bg.b);
        const gates_draw_cmd_t *txt = find_text(&dl, "pct", c.y);
        GT_ASSERT(txt != nullptr && txt->rect.x == bar.x + bw + 4);
    }
    /* Icon and text: the icon at the cell's start, the text after it. */
    gates_rect_t fc = cell_rect(&a, 0, 3);
    const gates_draw_cmd_t *im = find_rect(&dl, GATES_DRAW_IMAGE, (gates_rect_t){ fc.x + 4, fc.y + (fc.h - 16) / 2, 16, 16 });
    GT_ASSERT(im != nullptr && im->image == gates_tree_image(a.t, a.m.icon));
    const gates_draw_cmd_t *ft = find_text(&dl, "f0.txt", fc.y);
    GT_ASSERT(ft != nullptr && ft->rect.x == fc.x + 4 + 16 + 4);
    /* Custom paint: once per painted row, the whole cell, the selected flag. */
    GT_ASSERT(a.own.calls == 6);
    for (int i = 0; i < 6; i++) {
        GT_ASSERT(a.own.ids[i] == (gates_item_id_t)(100 + i));
        gates_rect_t oc = cell_rect(&a, (gates_u64)i, 5);
        GT_ASSERT(a.own.rects[i].x == oc.x && a.own.rects[i].y == oc.y && a.own.rects[i].w == oc.w &&
                  a.own.rects[i].h == oc.h);
        GT_ASSERT(a.own.selected[i] == (i == 1));
        GT_ASSERT(find_rect(&dl, GATES_DRAW_RECT, (gates_rect_t){ oc.x + 1, oc.y + 1, 5, 5 }) != nullptr);
    }
    /* A paint error stops the frame. */
    gates_draw_list_reset(&dl);
    a.own.fail = PROVEN_ERR_OUT_OF_BOUNDS;
    GT_ASSERT(gates_paint_tree(a.t, &dl, theme, be) == PROVEN_ERR_OUT_OF_BOUNDS);
    /* No icon: no image, the text keeps its place. */
    a.own.fail = GATES_OK;
    GT_ASSERT_OK(gates_image_remove(a.t, a.m.icon));
    gates_draw_list_reset(&dl);
    GT_ASSERT_OK(gates_paint_tree(a.t, &dl, theme, be));
    GT_ASSERT(find_rect(&dl, GATES_DRAW_IMAGE, (gates_rect_t){ fc.x + 4, fc.y + (fc.h - 16) / 2, 16, 16 }) == nullptr);
    ft = find_text(&dl, "f0.txt", fc.y);
    GT_ASSERT(ft != nullptr && ft->rect.x == fc.x + 4 + 16 + 4);
    gates_draw_list_deinit(&dl);
    free_app(&a);
}

/* -- editing by keyboard ---------------------------------------------------------------- */

static void test_f2_enter_escape(void) {
    app_t a;
    make_app(&a, 6, true);
    gates_node_t ed = gates_view_editor(a.t, a.view);
    gates_tree_set_focus(a.t, a.view);
    /* F2 without a selection: nothing. */
    GT_ASSERT(!key(a.t, GATES_KEY_F2));
    GT_ASSERT(!gates_view_editing(a.t, a.view, nullptr, nullptr));
    GT_ASSERT(key(a.t, GATES_KEY_DOWN)); /* row 100 */
    GT_ASSERT(key(a.t, GATES_KEY_DOWN)); /* row 101 */
    GT_ASSERT(key(a.t, GATES_KEY_F2));
    gates_item_id_t id = 0;
    gates_column_id_t col = 0;
    GT_ASSERT(gates_view_editing(a.t, a.view, &id, &col));
    GT_ASSERT(id == 101 && col == C_NAME);
    GT_ASSERT(focused(&a, ed) && !gates_node_hidden(a.t, ed));
    GT_ASSERT(str_is(gates_textbox_text(a.t, ed), "row1"));
    gates_u32 b = 0, e = 0;
    GT_ASSERT_OK(gates_textbox_selection(a.t, ed, &b, &e));
    GT_ASSERT(b == 0 && e == 4); /* the model's text, selected */
    layout(a.t);
    gates_rect_t er = gates_node_layout_rect(a.t, ed), cr = cell_rect(&a, 1, 0);
    GT_ASSERT(er.x == cr.x && er.y == cr.y && er.w == cr.w && er.h == cr.h);
    GT_ASSERT(er.h >= GATES_ACCESS_MIN_TARGET);
    /* Named after its column for assistive technology. */
    gates_access_info_t info;
    GT_ASSERT_OK(gates_access_info(a.t, ed, 0, &info));
    GT_ASSERT(str_is(info.name, "Name"));
    /* Escape: no change, focus back on the view. */
    GT_ASSERT(key(a.t, GATES_KEY_ESCAPE));
    GT_ASSERT(!gates_view_editing(a.t, a.view, nullptr, nullptr));
    GT_ASSERT(focused(&a, a.view) && gates_node_hidden(a.t, ed));
    GT_ASSERT(a.m.sets == 0);
    /* Enter with nothing typed: closes, reports nothing. */
    a.rec.n = 0;
    GT_ASSERT(key(a.t, GATES_KEY_F2));
    GT_ASSERT(key(a.t, GATES_KEY_ENTER));
    GT_ASSERT(!gates_view_editing(a.t, a.view, nullptr, nullptr) && a.m.sets == 0);
    dispatch(&a);
    GT_ASSERT(count_kind(&a.rec, GATES_EVENT_CELL_EDITED) == 0);
    /* Typed text and Enter: set_cell, CELL_EDITED, the new text shown. */
    GT_ASSERT(key(a.t, GATES_KEY_F2));
    type(a.t, "alpha");
    GT_ASSERT(key(a.t, GATES_KEY_ENTER));
    GT_ASSERT(a.m.sets == 1 && a.m.last_id == 101 && a.m.last_col == C_NAME);
    GT_ASSERT(strcmp(a.m.last_text, "alpha") == 0 && strcmp(a.m.rows[1].name, "alpha") == 0);
    GT_ASSERT(focused(&a, a.view) && gates_node_hidden(a.t, ed));
    dispatch(&a);
    GT_ASSERT(count_kind(&a.rec, GATES_EVENT_CELL_EDITED) == 1);
    GT_ASSERT(a.rec.kind[a.rec.n - 1] == GATES_EVENT_CELL_EDITED);
    GT_ASSERT(a.rec.item[a.rec.n - 1] == 101 && a.rec.result[a.rec.n - 1] == C_NAME);
    /* The editor's own events never reach a bubble handler. */
    GT_ASSERT(a.bubbled.n == 0);
    /* Enter in the editor is not the view's activation. */
    GT_ASSERT(count_kind(&a.rec, GATES_EVENT_ACTIVATED) == 0);
    /* Shift+F2 and Space on a view without the key's column do nothing. */
    gates_key_event_t sf2 = { .key = GATES_KEY_F2, .down = true, .shift = true };
    GT_ASSERT(!gates_input_key(a.t, &sf2));
    free_app(&a);
}

static void test_refusal(void) {
    app_t a;
    make_app(&a, 6, true);
    gates_node_t ed = gates_view_editor(a.t, a.view);
    GT_ASSERT_OK(gates_view_edit(a.t, a.view, 102, C_NAME));
    GT_ASSERT(gates_view_selected(a.t, a.view) == 102);
    GT_ASSERT(focused(&a, ed));
    type(a.t, "bad");
    a.m.refuse = PROVEN_ERR_INVALID_ARG;
    GT_ASSERT(key(a.t, GATES_KEY_ENTER));
    /* Refused: still open, marked invalid, nothing reported. */
    GT_ASSERT(gates_view_editing(a.t, a.view, nullptr, nullptr));
    GT_ASSERT(focused(&a, ed) && gates_textbox_invalid(a.t, ed));
    GT_ASSERT(strcmp(a.m.rows[2].name, "row2") == 0);
    GT_ASSERT(gates_view_end_edit(a.t, a.view, true) == PROVEN_ERR_INVALID_ARG);
    /* The view does not scroll under a refused edit. */
    gates_pointer_event_t w = { .action = GATES_POINTER_WHEEL, .pos = at(cell_rect(&a, 4, 4), 10), .wheel = { 0, -1 } };
    gates_u64 first = gates_view_first_row(a.t, a.view);
    (void)gates_input_pointer(a.t, &w);
    GT_ASSERT(gates_view_first_row(a.t, a.view) == first);
    GT_ASSERT(gates_view_editing(a.t, a.view, nullptr, nullptr));
    /* Another cell cannot open either. */
    GT_ASSERT(gates_view_edit(a.t, a.view, 103, C_NAME) == PROVEN_ERR_INVALID_ARG);
    /* Focus leaving drops the refused text. */
    int before = a.m.sets;
    gates_tree_set_focus(a.t, a.after);
    GT_ASSERT(a.m.sets == before + 1);
    GT_ASSERT(!gates_view_editing(a.t, a.view, nullptr, nullptr));
    GT_ASSERT(focused(&a, a.after) && gates_node_hidden(a.t, ed));
    dispatch(&a);
    GT_ASSERT(count_kind(&a.rec, GATES_EVENT_CELL_EDITED) == 0);
    /* Escape after a refusal closes it; the next edit starts valid. */
    GT_ASSERT_OK(gates_view_edit(a.t, a.view, 102, C_NAME));
    type(a.t, "x");
    GT_ASSERT(key(a.t, GATES_KEY_ENTER));
    GT_ASSERT(gates_textbox_invalid(a.t, ed));
    GT_ASSERT(key(a.t, GATES_KEY_ESCAPE));
    GT_ASSERT(!gates_view_editing(a.t, a.view, nullptr, nullptr) && focused(&a, a.view));
    a.m.refuse = GATES_OK;
    GT_ASSERT_OK(gates_view_edit(a.t, a.view, 102, C_NAME));
    GT_ASSERT(!gates_textbox_invalid(a.t, ed));
    GT_ASSERT_OK(gates_view_end_edit(a.t, a.view, false));
    free_app(&a);
}

static void test_focus_leaving_commits(void) {
    app_t a;
    make_app(&a, 6, true);
    gates_node_t ed = gates_view_editor(a.t, a.view);
    GT_ASSERT_OK(gates_view_edit(a.t, a.view, 100, C_FILE));
    type(a.t, "new.bin");
    /* Tab moves on: the edit commits. */
    GT_ASSERT(key(a.t, GATES_KEY_TAB));
    GT_ASSERT(focused(&a, a.after));
    GT_ASSERT(strcmp(a.m.rows[0].file, "new.bin") == 0 && a.m.last_col == C_FILE);
    GT_ASSERT(gates_node_hidden(a.t, ed) && !gates_view_editing(a.t, a.view, nullptr, nullptr));
    dispatch(&a);
    GT_ASSERT(count_kind(&a.rec, GATES_EVENT_CELL_EDITED) == 1);
    /* Opening another edit commits the open one. */
    GT_ASSERT_OK(gates_view_edit(a.t, a.view, 101, C_NAME));
    type(a.t, "one");
    GT_ASSERT_OK(gates_view_edit(a.t, a.view, 102, C_FILE));
    GT_ASSERT(strcmp(a.m.rows[1].name, "one") == 0);
    gates_item_id_t id = 0;
    GT_ASSERT(gates_view_editing(a.t, a.view, &id, nullptr) && id == 102);
    GT_ASSERT(str_is(gates_textbox_text(a.t, ed), "f2.txt"));
    /* The icon column's editor starts after the icon. */
    layout(a.t);
    gates_rect_t er = gates_node_layout_rect(a.t, ed), cr = cell_rect(&a, 2, 3);
    GT_ASSERT(er.x == cr.x + 4 + 16 && er.w == cr.w - 4 - 16);
    /* A click on another row commits too (focus moves to the view). */
    type(a.t, "two");
    click(a.t, at(cell_rect(&a, 4, 4), 5), 1);
    GT_ASSERT(strcmp(a.m.rows[2].file, "two") == 0);
    GT_ASSERT(focused(&a, a.view) && gates_view_selected(a.t, a.view) == 104);
    /* Programmatic end: commit and cancel. */
    GT_ASSERT_OK(gates_view_edit(a.t, a.view, 103, C_NAME));
    type(a.t, "three");
    GT_ASSERT_OK(gates_view_end_edit(a.t, a.view, false));
    GT_ASSERT(strcmp(a.m.rows[3].name, "row3") == 0 && focused(&a, a.view));
    GT_ASSERT_OK(gates_view_edit(a.t, a.view, 103, C_NAME));
    type(a.t, "three");
    GT_ASSERT_OK(gates_view_end_edit(a.t, a.view, true));
    GT_ASSERT(strcmp(a.m.rows[3].name, "three") == 0);
    /* Invalid requests. */
    GT_ASSERT(gates_view_edit(a.t, a.view, 103, C_NOTE) == PROVEN_ERR_INVALID_ARG);  /* not editable */
    GT_ASSERT(gates_view_edit(a.t, a.view, 103, C_DONE) == PROVEN_ERR_INVALID_ARG);  /* a check column */
    GT_ASSERT(gates_view_edit(a.t, a.view, 103, 77) == PROVEN_ERR_INVALID_ARG);      /* no such column */
    GT_ASSERT(gates_view_edit(a.t, a.view, 999, C_NAME) == PROVEN_ERR_INVALID_ARG);  /* no such row */
    GT_ASSERT(gates_view_edit(a.t, a.view, 0, C_NAME) == PROVEN_ERR_INVALID_ARG);
    free_app(&a);
}

/* -- cell navigation (0.16.0, T073) ------------------------------------------------------- */

static bool keym(gates_tree_t *t, gates_key_t k, bool shift) {
    gates_key_event_t e = { .key = k, .down = true, .shift = shift };
    bool r = gates_input_key(t, &e);
    e.down = false;
    (void)gates_input_key(t, &e);
    return r;
}

static bool editing_at(app_t *a, gates_item_id_t want_id, gates_column_id_t want_col) {
    gates_item_id_t id = 0;
    gates_column_id_t col = 0;
    return gates_view_editing(a->t, a->view, &id, &col) && id == want_id && col == want_col &&
           focused(a, gates_view_editor(a->t, a->view)) && gates_view_selected(a->t, a->view) == want_id;
}

static void test_cell_navigation(void) {
    app_t a;
    nav = true;
    make_app(&a, 3, true); /* editable text cells: Name (position 0) and File (3); Done is a check */
    nav = false;
    gates_node_t ed = gates_view_editor(a.t, a.view);
    gates_tree_set_focus(a.t, a.view);
    /* Not editing: Enter starts editing F2's cell of the selected row; no ACTIVATED. */
    GT_ASSERT(key(a.t, GATES_KEY_DOWN)); /* row 100 */
    GT_ASSERT(key(a.t, GATES_KEY_ENTER));
    GT_ASSERT(editing_at(&a, 100, C_NAME));
    dispatch(&a);
    GT_ASSERT(count_kind(&a.rec, GATES_EVENT_ACTIVATED) == 0);
    /* Tab: commit, then the next editable text cell in the row (the check column is passed over). */
    a.rec.n = 0;
    type(a.t, "a0");
    GT_ASSERT(key(a.t, GATES_KEY_TAB));
    GT_ASSERT(strcmp(a.m.rows[0].name, "a0") == 0);
    GT_ASSERT(editing_at(&a, 100, C_FILE));
    GT_ASSERT(str_is(gates_textbox_text(a.t, ed), "f0.txt"));
    /* Past the row's end: the first editable cell of the next row, which becomes selected. */
    GT_ASSERT(key(a.t, GATES_KEY_TAB));
    GT_ASSERT(editing_at(&a, 101, C_NAME));
    /* Shift+Tab before the row's start: the last editable cell of the previous row. */
    GT_ASSERT(keym(a.t, GATES_KEY_TAB, true));
    GT_ASSERT(editing_at(&a, 100, C_FILE));
    /* Enter: commit, the same column in the next row; Shift+Enter the row above. */
    type(a.t, "x.bin");
    GT_ASSERT(key(a.t, GATES_KEY_ENTER));
    GT_ASSERT(strcmp(a.m.rows[0].file, "x.bin") == 0);
    GT_ASSERT(editing_at(&a, 101, C_FILE));
    GT_ASSERT(keym(a.t, GATES_KEY_ENTER, true));
    GT_ASSERT(editing_at(&a, 100, C_FILE));
    /* Down / Up: the same column in the row below / above; none there: stay. */
    GT_ASSERT(key(a.t, GATES_KEY_DOWN));
    GT_ASSERT(editing_at(&a, 101, C_FILE));
    GT_ASSERT(key(a.t, GATES_KEY_DOWN));
    GT_ASSERT(editing_at(&a, 102, C_FILE));
    GT_ASSERT(key(a.t, GATES_KEY_DOWN));
    GT_ASSERT(editing_at(&a, 102, C_FILE));
    GT_ASSERT(key(a.t, GATES_KEY_UP));
    GT_ASSERT(editing_at(&a, 101, C_FILE));
    /* Left / Right move the caret inside the text; at its start / end they move to the cell beside. */
    gates_u32 b = 0, e = 0;
    GT_ASSERT_OK(gates_textbox_selection(a.t, ed, &b, &e));
    GT_ASSERT(b == 0 && e == 6);         /* "f1.txt" selected on arrival */
    GT_ASSERT(key(a.t, GATES_KEY_LEFT)); /* the selection collapses: still this cell */
    GT_ASSERT(editing_at(&a, 101, C_FILE));
    GT_ASSERT(key(a.t, GATES_KEY_LEFT)); /* at the start: the cell before */
    GT_ASSERT(editing_at(&a, 101, C_NAME));
    GT_ASSERT(key(a.t, GATES_KEY_RIGHT)); /* collapses to the end */
    GT_ASSERT(editing_at(&a, 101, C_NAME));
    GT_ASSERT(key(a.t, GATES_KEY_LEFT));  /* inside the text: the caret moves */
    GT_ASSERT(editing_at(&a, 101, C_NAME));
    GT_ASSERT(key(a.t, GATES_KEY_RIGHT)); /* back at the end */
    GT_ASSERT(key(a.t, GATES_KEY_RIGHT)); /* at the end: the cell after */
    GT_ASSERT(editing_at(&a, 101, C_FILE));
    GT_ASSERT(key(a.t, GATES_KEY_RIGHT)); /* collapse */
    GT_ASSERT(key(a.t, GATES_KEY_RIGHT)); /* no cell after in the row: stay */
    GT_ASSERT(editing_at(&a, 101, C_FILE));
    /* Shift with the arrows selects text, as in any text box. */
    GT_ASSERT(keym(a.t, GATES_KEY_LEFT, true));
    GT_ASSERT_OK(gates_textbox_selection(a.t, ed, &b, &e));
    GT_ASSERT(b == 6 && e == 5 && editing_at(&a, 101, C_FILE)); /* anchor, caret */
    /* Each commit with a change reported CELL_EDITED; moving reported SELECTION_CHANGED (person). */
    dispatch(&a);
    GT_ASSERT(count_kind(&a.rec, GATES_EVENT_CELL_EDITED) == 2);
    GT_ASSERT(count_kind(&a.rec, GATES_EVENT_SELECTION_CHANGED) >= 1); /* queued ones merge */
    /* A composition takes the keys first. */
    (void)gates_input_preedit(a.t, GATES_STR("ka"), 2);
    GT_ASSERT(key(a.t, GATES_KEY_DOWN) || true);
    GT_ASSERT(editing_at(&a, 101, C_FILE));
    (void)gates_input_preedit_cancel(a.t);
    /* A refused commit keeps the editor open and marked invalid; nothing moves. */
    type(a.t, "bad");
    a.m.refuse = PROVEN_ERR_INVALID_ARG;
    GT_ASSERT(key(a.t, GATES_KEY_TAB));
    GT_ASSERT(editing_at(&a, 101, C_FILE) && gates_textbox_invalid(a.t, ed));
    GT_ASSERT(key(a.t, GATES_KEY_DOWN));
    GT_ASSERT(editing_at(&a, 101, C_FILE));
    a.m.refuse = GATES_OK;
    GT_ASSERT(key(a.t, GATES_KEY_ESCAPE)); /* Escape cancels, as before */
    GT_ASSERT(!gates_view_editing(a.t, a.view, nullptr, nullptr) && focused(&a, a.view));
    /* Tab on the last editable cell of the last row commits and leaves the view. */
    GT_ASSERT_OK(gates_view_edit(a.t, a.view, 102, C_FILE));
    type(a.t, "end");
    GT_ASSERT(key(a.t, GATES_KEY_TAB));
    GT_ASSERT(strcmp(a.m.rows[2].file, "end") == 0);
    GT_ASSERT(!gates_view_editing(a.t, a.view, nullptr, nullptr) && focused(&a, a.after));
    /* Shift+Tab on the first cell of the first row leaves backwards. */
    GT_ASSERT_OK(gates_view_edit(a.t, a.view, 100, C_NAME));
    GT_ASSERT(keym(a.t, GATES_KEY_TAB, true));
    GT_ASSERT(!gates_view_editing(a.t, a.view, nullptr, nullptr));
    GT_ASSERT(!focused(&a, a.view) && !focused(&a, ed));
    /* Enter on the last row commits only (as without the flag). */
    GT_ASSERT_OK(gates_view_edit(a.t, a.view, 102, C_NAME));
    GT_ASSERT(key(a.t, GATES_KEY_ENTER));
    GT_ASSERT(!gates_view_editing(a.t, a.view, nullptr, nullptr) && focused(&a, a.view));
    /* Letters on a selected row search rows (type-ahead, owner: no type-to-edit); no editor opens. */
    gates_u64 now = 9000;
    gates_tree_set_clock(a.t, fake_now, fake_changed, &now);
    type(a.t, "f1"); /* in the current column, File (where the editor last was) */
    GT_ASSERT(gates_view_selected(a.t, a.view) == 101);
    GT_ASSERT(!gates_view_editing(a.t, a.view, nullptr, nullptr) && focused(&a, a.view));
    free_app(&a);

    /* With no editable text cell, Enter activates as before. */
    nav = true;
    make_app(&a, 3, false);
    nav = false;
    gates_tree_set_focus(a.t, a.view);
    GT_ASSERT(key(a.t, GATES_KEY_DOWN));
    GT_ASSERT(key(a.t, GATES_KEY_ENTER));
    GT_ASSERT(!gates_view_editing(a.t, a.view, nullptr, nullptr));
    dispatch(&a);
    GT_ASSERT(count_kind(&a.rec, GATES_EVENT_ACTIVATED) == 1);
    free_app(&a);

    /* Without the flag nothing changes: Enter activates, Tab and Down in the editor as before. */
    make_app(&a, 3, true);
    gates_tree_set_focus(a.t, a.view);
    GT_ASSERT(key(a.t, GATES_KEY_DOWN));
    GT_ASSERT(key(a.t, GATES_KEY_ENTER));
    GT_ASSERT(!gates_view_editing(a.t, a.view, nullptr, nullptr));
    dispatch(&a);
    GT_ASSERT(count_kind(&a.rec, GATES_EVENT_ACTIVATED) == 1);
    GT_ASSERT_OK(gates_view_edit(a.t, a.view, 100, C_NAME));
    GT_ASSERT(key(a.t, GATES_KEY_DOWN) || true);
    GT_ASSERT(editing_at(&a, 100, C_NAME));
    GT_ASSERT(key(a.t, GATES_KEY_LEFT) || true);
    GT_ASSERT(key(a.t, GATES_KEY_LEFT) || true);
    GT_ASSERT(editing_at(&a, 100, C_NAME));
    GT_ASSERT(key(a.t, GATES_KEY_ENTER));
    GT_ASSERT(!gates_view_editing(a.t, a.view, nullptr, nullptr) && focused(&a, a.view));
    GT_ASSERT_OK(gates_view_edit(a.t, a.view, 100, C_NAME));
    GT_ASSERT(key(a.t, GATES_KEY_TAB));
    GT_ASSERT(!gates_view_editing(a.t, a.view, nullptr, nullptr) && focused(&a, a.after));
    free_app(&a);
}

/* -- editing by pointer ------------------------------------------------------------------ */

static void test_double_click(void) {
    app_t a;
    make_app(&a, 6, true);
    gates_node_t ed = gates_view_editor(a.t, a.view);
    gates_rect_t name = cell_rect(&a, 2, 0), note = cell_rect(&a, 2, 4), file = cell_rect(&a, 3, 3);
    /* A double click on a row that was not selected only selects it. */
    click(a.t, at(name, 10), 1);
    click(a.t, at(name, 10), 2);
    GT_ASSERT(gates_view_editing(a.t, a.view, nullptr, nullptr));
    gates_column_id_t col = 0;
    GT_ASSERT(gates_view_editing(a.t, a.view, nullptr, &col) && col == C_NAME);
    GT_ASSERT(focused(&a, ed));
    GT_ASSERT(key(a.t, GATES_KEY_ESCAPE));
    /* On a cell that is not editable: the row activates. */
    a.rec.n = 0;
    click(a.t, at(note, 10), 2);
    GT_ASSERT(!gates_view_editing(a.t, a.view, nullptr, nullptr));
    dispatch(&a);
    GT_ASSERT(count_kind(&a.rec, GATES_EVENT_ACTIVATED) == 1);
    /* The first click of a pair on another row selects; the second edits there. */
    click(a.t, at(file, 30), 1);
    GT_ASSERT(!gates_view_editing(a.t, a.view, nullptr, nullptr));
    click(a.t, at(file, 30), 2);
    GT_ASSERT(gates_view_editing(a.t, a.view, nullptr, &col) && col == C_FILE);
    GT_ASSERT_OK(gates_view_end_edit(a.t, a.view, false));
    /* Read-only model: a double click activates, F2 does nothing. */
    free_app(&a);
    make_app(&a, 6, false);
    name = cell_rect(&a, 2, 0);
    click(a.t, at(name, 10), 1);
    click(a.t, at(name, 10), 2);
    GT_ASSERT(!gates_view_editing(a.t, a.view, nullptr, nullptr));
    GT_ASSERT(!key(a.t, GATES_KEY_F2));
    GT_ASSERT(gates_view_edit(a.t, a.view, 102, C_NAME) == PROVEN_ERR_INVALID_ARG);
    dispatch(&a);
    GT_ASSERT(count_kind(&a.rec, GATES_EVENT_ACTIVATED) == 1);
    free_app(&a);
}

static void test_checks(void) {
    app_t a;
    make_app(&a, 6, true);
    gates_rect_t c0 = cell_rect(&a, 0, 1);
    /* A click on the box (the row's height tall) toggles row 0 on. */
    click(a.t, at(c0, 4 + 6), 1);
    GT_ASSERT(a.m.rows[0].done && a.m.sets == 1 && a.m.last_checked && a.m.last_col == C_DONE);
    GT_ASSERT(gates_view_selected(a.t, a.view) == 100);
    click(a.t, (gates_point_t){ c0.x + 2, c0.y + 1 }, 1); /* the top edge of the row still counts */
    GT_ASSERT(!a.m.rows[0].done && a.m.sets == 2);
    /* A click right of the box selects only. */
    click(a.t, at(c0, 4 + 12 + 4 + 2), 1);
    GT_ASSERT(a.m.sets == 2);
    dispatch(&a);
    GT_ASSERT(count_kind(&a.rec, GATES_EVENT_CELL_EDITED) == 2);
    GT_ASSERT(a.rec.result[a.rec.n - 1] == C_DONE || a.rec.kind[a.rec.n - 1] != GATES_EVENT_CELL_EDITED);
    /* Space toggles the selected row's first editable check column. */
    gates_tree_set_focus(a.t, a.view);
    GT_ASSERT(key(a.t, GATES_KEY_DOWN)); /* row 101, done */
    a.rec.n = 0;
    GT_ASSERT(key(a.t, GATES_KEY_SPACE));
    GT_ASSERT(!a.m.rows[1].done && a.m.last_id == 101);
    dispatch(&a);
    GT_ASSERT(count_kind(&a.rec, GATES_EVENT_CELL_EDITED) == 1);
    for (int i = 0; i < a.rec.n; i++) {
        if (a.rec.kind[i] == GATES_EVENT_CELL_EDITED) GT_ASSERT(a.rec.item[i] == 101 && a.rec.result[i] == C_DONE);
    }
    /* A refused toggle changes and reports nothing. */
    a.m.refuse = PROVEN_ERR_INVALID_ARG;
    a.rec.n = 0;
    GT_ASSERT(key(a.t, GATES_KEY_SPACE));
    GT_ASSERT(!a.m.rows[1].done);
    dispatch(&a);
    GT_ASSERT(count_kind(&a.rec, GATES_EVENT_CELL_EDITED) == 0);
    a.m.refuse = GATES_OK;
    /* Read-only: Space is not taken, a click on the box only selects. */
    free_app(&a);
    make_app(&a, 6, false);
    gates_tree_set_focus(a.t, a.view);
    GT_ASSERT(key(a.t, GATES_KEY_DOWN));
    gates_key_event_t sp = { .key = GATES_KEY_SPACE, .down = true };
    GT_ASSERT(!gates_input_key(a.t, &sp));
    sp.down = false;
    (void)gates_input_key(a.t, &sp);
    click(a.t, at(cell_rect(&a, 0, 1), 10), 1);
    GT_ASSERT(a.m.sets == 0 && !a.m.rows[0].done);
    free_app(&a);
}

/* -- 0.8.0: type-ahead, the current column, copying a row ------------------------------------ */

static gates_u64 fake_now(void *ctx) { return *(gates_u64 *)ctx; }
static void fake_changed(void *ctx) { (void)ctx; }
static char clip_text[128];
static gates_err_t clip_fail;
static gates_err_t clip_set(void *ctx, gates_str_t t) {
    (void)ctx;
    if (!gates_is_ok(clip_fail)) return clip_fail;
    size_t n = t.size < sizeof clip_text - 1 ? t.size : sizeof clip_text - 1;
    memcpy(clip_text, t.ptr, n);
    clip_text[n] = 0;
    return GATES_OK;
}
static gates_err_t clip_get(void *ctx, gates_allocator_t a, gates_u8 **out, gates_usize_t *n) {
    (void)ctx;
    (void)a;
    *out = nullptr;
    *n = 0;
    return GATES_OK;
}

static void test_keyboard_extras(void) {
    app_t a;
    make_app(&a, 6, true);
    const char *names[6] = { "apple", "banana", "avocado", "Berry", "cherry", "apricot" };
    for (int i = 0; i < 6; i++) snprintf(a.m.rows[i].name, sizeof a.m.rows[i].name, "%s", names[i]);
    gates_u64 now = 5000;
    gates_tree_set_clock(a.t, fake_now, fake_changed, &now);
    gates_tree_set_clipboard(a.t, &(gates_clipboard_t){ .get_text = clip_get, .set_text = clip_set });
    gates_tree_set_focus(a.t, a.view);
    /* Type-ahead: the next row starting with the letters, any case for ASCII. */
    GT_ASSERT(gates_input_char(a.t, ' ') == GATES_INPUT_IGNORED); /* Space starts no search */
    type(a.t, "b");
    GT_ASSERT(gates_view_selected(a.t, a.view) == 101);
    type(a.t, "e");
    GT_ASSERT(gates_view_selected(a.t, a.view) == 103); /* "be": Berry */
    now += 1000; /* a pause starts over */
    type(a.t, "a");
    GT_ASSERT(gates_view_selected(a.t, a.view) == 105);
    type(a.t, "a"); /* the same letter again: the next one, around the end */
    GT_ASSERT(gates_view_selected(a.t, a.view) == 100);
    type(a.t, "a");
    GT_ASSERT(gates_view_selected(a.t, a.view) == 102);
    now += 999;
    type(a.t, "v"); /* "aaav" matches nothing: the selection stays */
    GT_ASSERT(gates_view_selected(a.t, a.view) == 102);
    GT_ASSERT(key(a.t, GATES_KEY_DOWN)); /* a move ends the search */
    type(a.t, "c");
    GT_ASSERT(gates_view_selected(a.t, a.view) == 104);
    GT_ASSERT(key(a.t, GATES_KEY_RIGHT));
    type(a.t, "ap");
    GT_ASSERT(gates_view_selected(a.t, a.view) == 105);
    /* The current column: Ctrl+Right/Left over the shown columns; F2 edits it. */
    gates_key_event_t cr = { .key = GATES_KEY_RIGHT, .down = true, .ctrl = true };
    gates_key_event_t cl = { .key = GATES_KEY_LEFT, .down = true, .ctrl = true };
    GT_ASSERT(gates_input_key(a.t, &cl)); /* none yet: from the last */
    GT_ASSERT(gates_input_key(a.t, &cl) && gates_input_key(a.t, &cl)); /* Note, File */
    GT_ASSERT(key(a.t, GATES_KEY_F2));
    gates_column_id_t col = 0;
    GT_ASSERT(gates_view_editing(a.t, a.view, nullptr, &col) && col == C_FILE);
    GT_ASSERT(key(a.t, GATES_KEY_ESCAPE));
    for (int i = 0; i < 8; i++) (void)gates_input_key(a.t, &cl); /* stops at the first */
    GT_ASSERT(gates_input_key(a.t, &cr)); /* Done */
    bool was = a.m.rows[5].done;
    GT_ASSERT(key(a.t, GATES_KEY_SPACE) && a.m.rows[5].done != was);
    GT_ASSERT(gates_input_key(a.t, &cr)); /* Progress: F2 falls back to the first text column */
    GT_ASSERT(key(a.t, GATES_KEY_F2));
    GT_ASSERT(gates_view_editing(a.t, a.view, nullptr, &col) && col == C_NAME);
    GT_ASSERT(key(a.t, GATES_KEY_ESCAPE));
    /* It is drawn inside the selected row's ring. */
    gates_draw_list_t dl;
    GT_ASSERT_OK(gates_draw_list_init(&dl, (gates_allocator_t){0}, 0));
    GT_ASSERT_OK(gates_paint_tree(a.t, &dl, theme, be));
    gates_rect_t pc = cell_rect(&a, 5, 2);
    gates_i32 fw = gates_theme_focus_width(theme);
    bool outlined = false;
    for (gates_u32 i = 0; i < gates_draw_list_len(&dl); i++) {
        const gates_draw_cmd_t *c = gates_draw_list_at(&dl, i);
        if (c->kind == GATES_DRAW_BORDER && c->rect.x == pc.x + fw && c->rect.y == pc.y + fw &&
            c->rect.w == pc.w - 2 * fw) {
            outlined = true;
        }
    }
    GT_ASSERT(outlined);
    gates_draw_list_deinit(&dl);
    for (int i = 0; i < 10; i++) (void)gates_input_key(a.t, &cr); /* stops at the last (Own) */
    GT_ASSERT(gates_input_key(a.t, &cl) && gates_input_key(a.t, &cl)); /* Note, File */
    GT_ASSERT(key(a.t, GATES_KEY_F2));
    GT_ASSERT(gates_view_editing(a.t, a.view, nullptr, &col) && col == C_FILE);
    GT_ASSERT(key(a.t, GATES_KEY_ESCAPE));
    for (int i = 0; i < 6; i++) (void)gates_input_key(a.t, &cl); /* back to Name */
    /* A press on a cell makes its column current. */
    click(a.t, at(cell_rect(&a, 4, 3), 30), 1);
    GT_ASSERT(key(a.t, GATES_KEY_F2));
    GT_ASSERT(gates_view_editing(a.t, a.view, nullptr, &col) && col == C_FILE);
    GT_ASSERT(key(a.t, GATES_KEY_ESCAPE));
    /* 0.10.0: typing searches the current column (here File), not the first. */
    snprintf(a.m.rows[1].file, sizeof a.m.rows[1].file, "zeta.txt");
    snprintf(a.m.rows[3].file, sizeof a.m.rows[3].file, "Zulu.md");
    now += 2000;
    type(a.t, "z");
    GT_ASSERT(gates_view_selected(a.t, a.view) == 101);
    type(a.t, "u");
    GT_ASSERT(gates_view_selected(a.t, a.view) == 103); /* "zu": Zulu.md */
    now += 2000;
    type(a.t, "b"); /* no file starts with b; names do, but Name is not current */
    GT_ASSERT(gates_view_selected(a.t, a.view) == 103);
    /* A hidden current column: back to the first shown. */
    GT_ASSERT_OK(gates_view_set_column_hidden(a.t, a.view, C_FILE, true));
    now += 2000;
    type(a.t, "b");
    GT_ASSERT(gates_view_selected(a.t, a.view) == 101); /* banana */
    GT_ASSERT_OK(gates_view_set_column_hidden(a.t, a.view, C_FILE, false));
    GT_ASSERT_OK(gates_view_set_selected(a.t, a.view, 104)); /* back where the copy below expects */
    /* Ctrl+C: the selected row's shown cells, tab-separated. */
    gates_key_event_t cc = { .key = GATES_KEY_C, .down = true, .ctrl = true };
    GT_ASSERT(gates_input_key(a.t, &cc));
    GT_ASSERT(strcmp(clip_text, "cherry\t\tpct\tf4.txt\tnote\tnote") == 0);
    GT_ASSERT_OK(gates_view_set_column_hidden(a.t, a.view, C_PROG, true));
    GT_ASSERT_OK(gates_view_move_column(a.t, a.view, C_NOTE, 0));
    GT_ASSERT(gates_input_key(a.t, &cc));
    GT_ASSERT(strcmp(clip_text, "note\tcherry\t\tf4.txt\tnote") == 0);
    clip_fail = PROVEN_ERR_BUSY;
    GT_ASSERT(gates_input_key(a.t, &cc));
    GT_ASSERT(gates_input_take_error(a.t) == PROVEN_ERR_BUSY);
    clip_fail = GATES_OK;
    free_app(&a);
    /* Nothing selected: Ctrl+C is not the view's. */
    make_app(&a, 3, true);
    gates_tree_set_clipboard(a.t, &(gates_clipboard_t){ .get_text = clip_get, .set_text = clip_set });
    gates_tree_set_focus(a.t, a.view);
    GT_ASSERT(!gates_input_key(a.t, &cc));
    type(a.t, "r"); /* no clock: letters still search */
    GT_ASSERT(gates_view_selected(a.t, a.view) == 100);
    free_app(&a);
}

/* -- 0.10.0: cells as accessibility elements ------------------------------------------------- */

static void test_cells_access(void) {
    app_t a;
    make_app(&a, 6, true);
    gates_tree_t *t = a.t;
    GT_ASSERT(gates_access_cell_count(t, a.view, 101) == 6);
    GT_ASSERT(gates_access_cell_count(t, a.view, 0) == 0 && gates_access_cell_count(t, a.view, 999) == 0);
    GT_ASSERT(gates_access_cell_count(t, a.after, 101) == 0);
    gates_access_info_t i;
    /* A text cell: its text as name and value, its column's label as description, editable. */
    GT_ASSERT_OK(gates_access_cell_info(t, a.view, 101, 1, &i));
    GT_ASSERT(i.role == GATES_ROLE_CELL && str_is(i.name, "row1") && str_is(i.value, "row1") &&
              str_is(i.description, "Name") && (i.actions & GATES_ACCESS_SET_VALUE) && i.column == 0);
    GT_ASSERT(i.set_position == 2 && i.set_size == 6 && i.column_count == 6);
    gates_rect_t cr = cell_rect(&a, 1, 0);
    GT_ASSERT(i.bounds.x == cr.x && i.bounds.y == cr.y && i.bounds.w == cr.w);
    /* A check cell: CHECKABLE, CHECKED as the model says, TOGGLE when editable. */
    GT_ASSERT_OK(gates_access_cell_info(t, a.view, 101, 2, &i));
    GT_ASSERT((i.states & GATES_ACCESS_CHECKABLE) && (i.states & GATES_ACCESS_CHECKED) && (i.actions & GATES_ACCESS_TOGGLE));
    GT_ASSERT_OK(gates_access_cell_info(t, a.view, 100, 2, &i));
    GT_ASSERT((i.states & GATES_ACCESS_CHECKABLE) && !(i.states & GATES_ACCESS_CHECKED));
    /* A progress cell: a range read as a percent, never editable. */
    GT_ASSERT_OK(gates_access_cell_info(t, a.view, 102, 3, &i));
    GT_ASSERT(i.has_range && i.range_value == 500 && i.range_max == 1000 && i.range_scale == 10 &&
              (i.states & GATES_ACCESS_READ_ONLY) && i.actions == 0);
    /* A plain (not editable) column is read-only. */
    GT_ASSERT_OK(gates_access_cell_info(t, a.view, 101, 5, &i));
    GT_ASSERT(str_is(i.value, "note") && (i.states & GATES_ACCESS_READ_ONLY) && !(i.actions & GATES_ACCESS_SET_VALUE));
    GT_ASSERT(gates_access_cell_info(t, a.view, 101, 7, &i) == PROVEN_ERR_INVALID_ARG);
    GT_ASSERT(gates_access_cell_info(t, a.view, 101, 0, &i) == PROVEN_ERR_INVALID_ARG);
    /* Toggle and set value go through set_cell and report CELL_EDITED like a person's edit. */
    a.rec.n = 0;
    GT_ASSERT_OK(gates_access_cell_toggle(t, a.view, 101, 2));
    GT_ASSERT(!a.m.rows[1].done && a.m.last_col == C_DONE);
    GT_ASSERT_OK(gates_access_cell_set_value(t, a.view, 101, 1, GATES_STR("renamed")));
    GT_ASSERT(strcmp(a.m.rows[1].name, "renamed") == 0);
    dispatch(&a);
    GT_ASSERT(count_kind(&a.rec, GATES_EVENT_CELL_EDITED) == 2);
    GT_ASSERT_OK(gates_access_cell_info(t, a.view, 101, 1, &i));
    GT_ASSERT(str_is(i.name, "renamed"));
    GT_ASSERT(gates_access_cell_toggle(t, a.view, 101, 1) == PROVEN_ERR_INVALID_ARG);      /* not a check cell */
    GT_ASSERT(gates_access_cell_set_value(t, a.view, 101, 2, GATES_STR("x")) == PROVEN_ERR_INVALID_ARG);
    GT_ASSERT(gates_access_cell_set_value(t, a.view, 101, 3, GATES_STR("x")) == PROVEN_ERR_INVALID_ARG);
    GT_ASSERT(gates_access_cell_set_value(t, a.view, 101, 5, GATES_STR("x")) == PROVEN_ERR_PERMISSION);
    a.m.refuse = PROVEN_ERR_INVALID_ARG; /* the model says no: nothing changes, nothing reported */
    a.rec.n = 0;
    GT_ASSERT(gates_access_cell_set_value(t, a.view, 101, 1, GATES_STR("no")) == PROVEN_ERR_INVALID_ARG);
    dispatch(&a);
    GT_ASSERT(count_kind(&a.rec, GATES_EVENT_CELL_EDITED) == 0 && strcmp(a.m.rows[1].name, "renamed") == 0);
    a.m.refuse = GATES_OK;
    /* An open edit of the cell gives way to the value set. */
    GT_ASSERT_OK(gates_view_edit(t, a.view, 102, C_NAME));
    GT_ASSERT_OK(gates_access_cell_set_value(t, a.view, 102, 1, GATES_STR("direct")));
    GT_ASSERT(!gates_view_editing(t, a.view, nullptr, nullptr) && strcmp(a.m.rows[2].name, "direct") == 0);
    /* The cell under a point; none outside the rows. */
    gates_rect_t c4 = cell_rect(&a, 2, 3);
    GT_ASSERT(gates_access_cell_at(t, a.view, at(c4, 5)) == 4);
    GT_ASSERT(gates_access_cell_at(t, a.view, (gates_point_t){ 0, 0 }) == 0);
    gates_rect_t hc = gates_view_part_rect(t, a.view, GATES_VIEW_PART_HEADER, 3);
    GT_ASSERT(gates_access_cell_at(t, a.view, at(hc, 5)) == 0); /* the header is no cell */
    /* Hidden and moved columns: cells follow the shown order. */
    GT_ASSERT_OK(gates_view_set_column_hidden(t, a.view, C_DONE, true));
    GT_ASSERT(gates_access_cell_count(t, a.view, 101) == 5);
    GT_ASSERT_OK(gates_access_cell_info(t, a.view, 101, 2, &i));
    GT_ASSERT(str_is(i.description, "Progress"));
    /* Disabled: read, not changed. */
    GT_ASSERT_OK(gates_widget_set_disabled(t, a.view, true));
    GT_ASSERT_OK(gates_access_cell_info(t, a.view, 101, 1, &i));
    GT_ASSERT((i.states & GATES_ACCESS_DISABLED) && i.actions == 0);
    GT_ASSERT_OK(gates_access_cell_info(t, a.view, 101, 5, &i)); /* the File column's place now: after hiding Done */
    GT_ASSERT_OK(gates_view_set_column_hidden(t, a.view, C_DONE, false));
    GT_ASSERT_OK(gates_access_cell_info(t, a.view, 101, 2, &i)); /* a check cell: no toggle while disabled */
    GT_ASSERT((i.states & GATES_ACCESS_CHECKABLE) && i.actions == 0);
    GT_ASSERT(gates_access_cell_set_value(t, a.view, 101, 1, GATES_STR("x")) == PROVEN_ERR_INVALID_STATE);
    free_app(&a);
    /* Sideways scrolling of a table wider than its view. */
    make_app(&a, 6, false);
    t = a.t;
    GT_ASSERT(gates_access_cell_toggle(t, a.view, 101, 2) == PROVEN_ERR_PERMISSION); /* a read-only model */
    GT_ASSERT(a.m.sets == 0);
    gates_u32 pos = 99, page = 99;
    GT_ASSERT(!gates_access_hscroll_info(t, a.view, &pos, &page)); /* 540 of 640: fits */
    GT_ASSERT_OK(gates_layout_run(t, (gates_size_t){ 300, VH }, be));
    GT_ASSERT(gates_access_hscroll_info(t, a.view, &pos, &page) && pos == 0 && page > 0 && page < GATES_ACCESS_SCROLL_MAX);
    GT_ASSERT_OK(gates_access_info(t, a.view, 0, &i));
    GT_ASSERT(i.actions & GATES_ACCESS_SCROLL);
    GT_ASSERT_OK(gates_access_hscroll_to(t, a.view, GATES_ACCESS_SCROLL_MAX));
    GT_ASSERT(gates_access_hscroll_info(t, a.view, &pos, &page) && pos == GATES_ACCESS_SCROLL_MAX);
    GT_ASSERT(gates_view_scroll_x(t, a.view) > 0);
    GT_ASSERT_OK(gates_access_cell_info(t, a.view, 100, 1, &i)); /* the Name column is scrolled out */
    GT_ASSERT(i.states & GATES_ACCESS_OFFSCREEN);
    GT_ASSERT_OK(gates_access_hscroll_to(t, a.view, 0));
    GT_ASSERT(gates_view_scroll_x(t, a.view) == 0);
    GT_ASSERT(gates_access_hscroll_to(t, a.after, 0) == PROVEN_ERR_INVALID_ARG);
    free_app(&a);
}

/* -- 0.9.0: multi-selection (RFC-0007) ------------------------------------------------------ */

/* What a program does with a request: its own selection changes, then the view repaints. */
static void apply_request(model_t *m, gates_select_request_t kind, gates_item_id_t target, gates_item_id_t anchor) {
    gates_u64 t = 0, a = 0;
    bool have_t = m_index_of(m, target, &t), have_a = m_index_of(m, anchor, &a);
    if (!have_t) return;
    if (!have_a) a = t;
    gates_u64 lo = a < t ? a : t, hi = a < t ? t : a;
    switch (kind) {
    case GATES_SELECT_ONE: memset(m->selected, 0, sizeof m->selected); m->selected[t] = true; break;
    case GATES_SELECT_TOGGLE: m->selected[t] = !m->selected[t]; break;
    case GATES_SELECT_RANGE: memset(m->selected, 0, sizeof m->selected); /* fall through */
    case GATES_SELECT_ADD_RANGE: for (gates_u64 r = lo; r <= hi; r++) m->selected[r] = true; break;
    case GATES_SELECT_ALL: for (gates_u64 r = 0; r < m->n; r++) m->selected[r] = true; break;
    }
}

static void on_multi(gates_tree_t *tree, const gates_event_t *ev, void *user) {
    app_t *a = user;
    record(tree, ev, &a->rec);
    if (ev->kind == GATES_EVENT_SELECT_REQUESTED) {
        apply_request(&a->m, (gates_select_request_t)ev->result, ev->item, ev->anchor);
        GT_ASSERT_OK(gates_view_model_changed(tree, ev->source));
    }
}

static void make_multi(app_t *a, gates_u64 rows) {
    memset(a, 0, sizeof *a);
    make_cols(&a->own);
    GT_ASSERT_OK(gates_tree_create(&(gates_tree_desc_t){0}, &a->t));
    gates_node_t root = gates_tree_root(a->t);
    GT_ASSERT_OK(gates_layout_set(a->t, root, GATES_LAYOUT_KIND_COLUMN));
    gates_view_desc_t d = { .columns = cols, .column_count = 2, .header = true, .multi_select = true };
    GT_ASSERT_OK(gates_view_create(a->t, root, &d, &a->view));
    GT_ASSERT_OK(gates_layout_set_child_grow(a->t, a->view, 1));
    GT_ASSERT_OK(gates_widget_set_handler(a->t, a->view, on_multi, a));
    fill(&a->m, rows);
    gates_rows_model_t mb = bind(&a->m, true);
    GT_ASSERT(gates_view_set_model(a->t, a->view, &mb) == PROVEN_ERR_INVALID_ARG); /* no next_selected */
    mb.next_selected = m_next_sel;
    GT_ASSERT_OK(gates_view_set_model(a->t, a->view, &mb));
    layout(a->t);
}

static int sel_rects(app_t *a) {
    gates_draw_list_t dl;
    GT_ASSERT_OK(gates_draw_list_init(&dl, (gates_allocator_t){0}, 0));
    GT_ASSERT_OK(gates_paint_tree(a->t, &dl, theme, be));
    gates_color_t sb = gates_theme_color(theme, GATES_COLOR_SELECTION_BG);
    gates_rect_t body = gates_view_part_rect(a->t, a->view, GATES_VIEW_PART_BODY, 0);
    int n = 0;
    for (gates_u32 i = 0; i < gates_draw_list_len(&dl); i++) {
        const gates_draw_cmd_t *c = gates_draw_list_at(&dl, i);
        if (c->kind == GATES_DRAW_RECT && c->rect.w == body.w && c->color.r == sb.r && c->color.g == sb.g &&
            c->color.b == sb.b) {
            n++;
        }
    }
    gates_draw_list_deinit(&dl);
    return n;
}

static bool only(const model_t *m, const char *pattern) { /* "1110..": row r selected when pattern[r] == '1' */
    for (gates_u64 r = 0; r < m->n; r++) {
        bool want = r < strlen(pattern) && pattern[r] == '1';
        if (m->selected[r] != want) return false;
    }
    return true;
}

static bool keyc(gates_tree_t *t, gates_key_t k, bool ctrl, bool shift) {
    gates_key_event_t e = { .key = k, .down = true, .ctrl = ctrl, .shift = shift };
    return gates_input_key(t, &e);
}

static void press_mod(app_t *a, gates_u64 row, bool ctrl, bool shift) {
    gates_pointer_event_t e = { .action = GATES_POINTER_DOWN, .button = GATES_BUTTON_LEFT,
                                .pos = at(cell_rect(a, row, 0), 10), .clicks = 1, .ctrl = ctrl, .shift = shift };
    (void)gates_input_pointer(a->t, &e);
    e.action = GATES_POINTER_UP;
    (void)gates_input_pointer(a->t, &e);
}

typedef struct big_t { gates_u64 n, calls; } big_t;
static gates_u64 b_count(void *u) { return ((big_t *)u)->n; }
static gates_item_id_t b_id_at(void *u, gates_u64 row) { return row < ((big_t *)u)->n ? row + 1 : 0; }
static bool b_index_of(void *u, gates_item_id_t id, gates_u64 *row) {
    if (id == 0 || id > ((big_t *)u)->n) return false;
    *row = id - 1;
    return true;
}
static gates_err_t b_cell(void *u, gates_item_id_t id, gates_column_id_t col, gates_cell_t *out) {
    (void)u; (void)id; (void)col;
    out->text = GATES_STR("x");
    return GATES_OK;
}
static gates_u64 b_sparse(void *u, gates_u64 row) { /* every 5000th row */
    big_t *b = u;
    b->calls++;
    gates_u64 r = (row + 4999) / 5000 * 5000;
    return r < b->n ? r : GATES_ROW_NONE;
}
static gates_u64 b_all(void *u, gates_u64 row) { /* everything selected: one flag */
    big_t *b = u;
    b->calls++;
    return row < b->n ? row : GATES_ROW_NONE;
}

static void test_multi_select(void) {
    app_t a;
    make_multi(&a, 8);
    gates_tree_set_clipboard(a.t, &(gates_clipboard_t){ .get_text = clip_get, .set_text = clip_set });
    gates_access_info_t info;
    GT_ASSERT_OK(gates_access_info(a.t, a.view, 0, &info));
    GT_ASSERT(info.states & GATES_ACCESS_MULTISELECT);
    gates_tree_set_focus(a.t, a.view);
    /* Keys: Down selects one; Shift extends from the anchor; Ctrl moves the focus only. */
    GT_ASSERT(key(a.t, GATES_KEY_DOWN));
    dispatch(&a);
    GT_ASSERT(only(&a.m, "1") && a.rec.kind[a.rec.n - 1] == GATES_EVENT_SELECT_REQUESTED &&
              a.rec.result[a.rec.n - 1] == GATES_SELECT_ONE && a.rec.anchor[a.rec.n - 1] == 100);
    GT_ASSERT(keyc(a.t, GATES_KEY_DOWN, false, true) && keyc(a.t, GATES_KEY_DOWN, false, true));
    dispatch(&a);
    GT_ASSERT(only(&a.m, "111") && a.rec.result[a.rec.n - 1] == GATES_SELECT_RANGE &&
              a.rec.item[a.rec.n - 1] == 102 && a.rec.anchor[a.rec.n - 1] == 100);
    GT_ASSERT(sel_rects(&a) == 3);
    a.rec.n = 0;
    GT_ASSERT(keyc(a.t, GATES_KEY_DOWN, true, false)); /* focus 103, nothing asked */
    dispatch(&a);
    GT_ASSERT(gates_view_selected(a.t, a.view) == 103 && only(&a.m, "111"));
    GT_ASSERT(sel_rects(&a) == 3); /* the focus row is not painted as selected */
    for (int i = 0; i < a.rec.n; i++) GT_ASSERT(a.rec.kind[i] != GATES_EVENT_SELECT_REQUESTED);
    GT_ASSERT(keyc(a.t, GATES_KEY_SPACE, true, false)); /* Ctrl+Space toggles the focus row */
    dispatch(&a);
    GT_ASSERT(only(&a.m, "1111") && sel_rects(&a) == 4);
    GT_ASSERT(keyc(a.t, GATES_KEY_SPACE, true, false) && keyc(a.t, GATES_KEY_SPACE, true, false)); /* never coalesced */
    dispatch(&a);
    GT_ASSERT(only(&a.m, "1111"));
    GT_ASSERT(keyc(a.t, GATES_KEY_UP, false, true)); /* Shift+Up: the range 103..102 */
    dispatch(&a);
    GT_ASSERT(only(&a.m, "0011") && a.rec.anchor[a.rec.n - 1] == 103);
    GT_ASSERT(keyc(a.t, GATES_KEY_A, true, false)); /* Ctrl+A */
    dispatch(&a);
    GT_ASSERT(only(&a.m, "11111111") && a.rec.result[a.rec.n - 1] == GATES_SELECT_ALL);
    /* Space with a check column still toggles the check, asks nothing. */
    a.rec.n = 0;
    bool was = a.m.rows[2].done;
    GT_ASSERT(key(a.t, GATES_KEY_SPACE));
    dispatch(&a);
    GT_ASSERT(a.m.rows[2].done != was && count_kind(&a.rec, GATES_EVENT_SELECT_REQUESTED) == 0);
    /* Pointer: click, Ctrl+click, Shift+click, Ctrl+Shift+click. */
    press_mod(&a, 4, false, false);
    dispatch(&a);
    GT_ASSERT(only(&a.m, "00001"));
    press_mod(&a, 1, true, false);
    dispatch(&a);
    GT_ASSERT(only(&a.m, "01001") && a.rec.result[a.rec.n - 1] == GATES_SELECT_TOGGLE);
    press_mod(&a, 3, false, true);
    dispatch(&a);
    GT_ASSERT(only(&a.m, "0111") && a.rec.anchor[a.rec.n - 1] == 101);
    press_mod(&a, 6, true, true);
    dispatch(&a);
    GT_ASSERT(only(&a.m, "0111111") && a.rec.result[a.rec.n - 1] == GATES_SELECT_ADD_RANGE);
    /* Ctrl+C: the selected rows, one per line, in model order. */
    memset(a.m.selected, 0, sizeof a.m.selected);
    a.m.selected[1] = a.m.selected[3] = true;
    GT_ASSERT_OK(gates_view_model_changed(a.t, a.view));
    gates_key_event_t cc = { .key = GATES_KEY_C, .down = true, .ctrl = true };
    GT_ASSERT(gates_input_key(a.t, &cc));
    GT_ASSERT(strcmp(clip_text, "row1\tyes\nrow3\tyes") == 0);
    /* Accessibility: items report the model's selection; joining and leaving are requests. */
    GT_ASSERT_OK(gates_access_info(a.t, a.view, 101, &info));
    GT_ASSERT(info.states & GATES_ACCESS_SELECTED);
    GT_ASSERT_OK(gates_access_info(a.t, a.view, 102, &info));
    GT_ASSERT(!(info.states & GATES_ACCESS_SELECTED));
    a.rec.n = 0;
    GT_ASSERT_OK(gates_access_set_item_selected(a.t, a.view, 101, true)); /* already: nothing */
    GT_ASSERT_OK(gates_access_set_item_selected(a.t, a.view, 102, true));
    dispatch(&a);
    GT_ASSERT(count_kind(&a.rec, GATES_EVENT_SELECT_REQUESTED) == 1 && only(&a.m, "0111"));
    GT_ASSERT_OK(gates_access_set_item_selected(a.t, a.view, 101, false));
    dispatch(&a);
    GT_ASSERT(only(&a.m, "0011"));
    GT_ASSERT_OK(gates_access_select(a.t, a.view, 105)); /* Select = ONE */
    dispatch(&a);
    GT_ASSERT(only(&a.m, "000001") && gates_view_selected(a.t, a.view) == 105);
    /* The program's set_selected starts a range there. */
    GT_ASSERT_OK(gates_view_set_selected(a.t, a.view, 102));
    GT_ASSERT(keyc(a.t, GATES_KEY_DOWN, false, true));
    dispatch(&a);
    GT_ASSERT(only(&a.m, "0011") && a.rec.anchor[a.rec.n - 1] == 102);
    free_app(&a);
    /* A single-select view refuses the multi-select action. */
    make_app(&a, 4, true);
    GT_ASSERT(gates_access_set_item_selected(a.t, a.view, 101, true) == PROVEN_ERR_INVALID_ARG);
    free_app(&a);

    /* Bounded: a billion rows all selected - painting asks only about painted rows; Ctrl+C asks
     * the program instead of copying more than GATES_VIEW_COPY_MAX rows. */
    big_t big = { .n = 1000000000ull };
    gates_tree_t *t;
    GT_ASSERT_OK(gates_tree_create(&(gates_tree_desc_t){0}, &t));
    GT_ASSERT_OK(gates_layout_set(t, gates_tree_root(t), GATES_LAYOUT_KIND_COLUMN));
    gates_node_t v;
    GT_ASSERT_OK(gates_view_create(t, gates_tree_root(t), &(gates_view_desc_t){ .multi_select = true }, &v));
    GT_ASSERT_OK(gates_layout_set_child_grow(t, v, 1));
    rec_t rec = {0};
    GT_ASSERT_OK(gates_widget_set_handler(t, v, record, &rec));
    gates_rows_model_t bm = { .user = &big, .count = b_count, .id_at = b_id_at, .index_of = b_index_of,
                              .cell = b_cell, .next_selected = b_all };
    GT_ASSERT_OK(gates_view_set_model(t, v, &bm));
    GT_ASSERT_OK(gates_layout_run(t, (gates_size_t){ VW, VH }, be));
    gates_draw_list_t dl;
    GT_ASSERT_OK(gates_draw_list_init(&dl, (gates_allocator_t){0}, 0));
    GT_ASSERT_OK(gates_paint_tree(t, &dl, theme, be));
    gates_draw_list_deinit(&dl);
    GT_ASSERT(big.calls > 0 && big.calls <= gates_view_visible_rows(t, v) + 2);
    bm.next_selected = b_sparse; /* a selected row far below the painted ones is not touched */
    GT_ASSERT_OK(gates_view_set_model(t, v, &bm));
    GT_ASSERT_OK(gates_draw_list_init(&dl, (gates_allocator_t){0}, 0));
    big.calls = 0;
    GT_ASSERT_OK(gates_paint_tree(t, &dl, theme, be));
    gates_draw_list_deinit(&dl);
    GT_ASSERT(big.calls == 2);
    bm.next_selected = b_all;
    GT_ASSERT_OK(gates_view_set_model(t, v, &bm));
    GT_ASSERT_OK(gates_layout_run(t, (gates_size_t){ VW, VH }, be));
    gates_tree_set_clipboard(t, &(gates_clipboard_t){ .get_text = clip_get, .set_text = clip_set });
    gates_tree_set_focus(t, v);
    strcpy(clip_text, "untouched");
    big.calls = 0;
    GT_ASSERT(gates_input_key(t, &cc));
    (void)gates_tree_dispatch_events(t, 0);
    GT_ASSERT(strcmp(clip_text, "untouched") == 0 && big.calls == GATES_VIEW_COPY_MAX + 1);
    GT_ASSERT(count_kind(&rec, GATES_EVENT_COPY_REQUESTED) == 1);
    gates_tree_destroy(t);
}

/* -- drag-to-select and the selection store (0.10.0) ------------------------------------ */

static void pmove(app_t *a, gates_point_t p) {
    gates_pointer_event_t e = { .action = GATES_POINTER_MOVE, .pos = p };
    (void)gates_input_pointer(a->t, &e);
}

static void pbutton(app_t *a, gates_pointer_action_t act, gates_point_t p, bool ctrl, gates_u32 clicks) {
    gates_pointer_event_t e = { .action = act, .button = GATES_BUTTON_LEFT, .pos = p, .ctrl = ctrl, .clicks = clicks };
    (void)gates_input_pointer(a->t, &e);
}

static int requests(const rec_t *r) { return count_kind(r, GATES_EVENT_SELECT_REQUESTED); }

static void test_drag_select(void) {
    app_t a;
    make_multi(&a, 40);
    /* Press row 0, drag to row 3: one RANGE 100..103; moving inside row 3 asks nothing more. */
    pbutton(&a, GATES_POINTER_DOWN, at(cell_rect(&a, 0, 0), 10), false, 1);
    dispatch(&a);
    GT_ASSERT(only(&a.m, "1"));
    a.rec.n = 0;
    pmove(&a, at(cell_rect(&a, 3, 0), 10));
    dispatch(&a);
    GT_ASSERT(requests(&a.rec) == 1 && a.rec.result[a.rec.n - 1] == GATES_SELECT_RANGE &&
              a.rec.item[a.rec.n - 1] == 103 && a.rec.anchor[a.rec.n - 1] == 100);
    GT_ASSERT(only(&a.m, "1111") && gates_view_selected(a.t, a.view) == 103);
    gates_point_t in3 = at(cell_rect(&a, 3, 0), 30);
    in3.y += 2;
    pmove(&a, in3);
    dispatch(&a);
    GT_ASSERT(requests(&a.rec) == 1);
    /* Back up to row 1: the range follows. */
    pmove(&a, at(cell_rect(&a, 1, 0), 10));
    dispatch(&a);
    GT_ASSERT(requests(&a.rec) == 2 && only(&a.m, "11") && gates_view_selected(a.t, a.view) == 101);
    /* Released: moving asks nothing. */
    pbutton(&a, GATES_POINTER_UP, at(cell_rect(&a, 1, 0), 10), false, 1);
    pmove(&a, at(cell_rect(&a, 5, 0), 10));
    dispatch(&a);
    GT_ASSERT(requests(&a.rec) == 2 && only(&a.m, "11"));
    /* Ctrl at the press: the rows passed are added (ADD_RANGE from the pressed row). */
    pbutton(&a, GATES_POINTER_DOWN, at(cell_rect(&a, 5, 0), 10), true, 1); /* Ctrl+press toggles 5 in */
    pmove(&a, at(cell_rect(&a, 6, 0), 10));
    pbutton(&a, GATES_POINTER_UP, at(cell_rect(&a, 6, 0), 10), true, 1);
    dispatch(&a);
    GT_ASSERT(only(&a.m, "1100011") && a.rec.result[a.rec.n - 1] == GATES_SELECT_ADD_RANGE &&
              a.rec.anchor[a.rec.n - 1] == 105);
    /* Past the bottom of the body: the view scrolls a row per move and takes the edge row. */
    gates_rect_t body = gates_view_part_rect(a.t, a.view, GATES_VIEW_PART_BODY, 0);
    gates_u32 vis = gates_view_visible_rows(a.t, a.view);
    GT_ASSERT(vis < 40);
    pbutton(&a, GATES_POINTER_DOWN, at(cell_rect(&a, 0, 0), 10), false, 1);
    gates_point_t below = { body.x + 10, body.y + body.h + 5 };
    pmove(&a, below);
    dispatch(&a);
    GT_ASSERT(gates_view_first_row(a.t, a.view) == 1);
    GT_ASSERT(gates_view_selected(a.t, a.view) == 100 + vis); /* the last whole row now shown */
    below.y += 1;
    pmove(&a, below);
    dispatch(&a);
    GT_ASSERT(gates_view_first_row(a.t, a.view) == 2 && gates_view_selected(a.t, a.view) == 101 + vis);
    GT_ASSERT(a.m.selected[0] && a.m.selected[1 + vis] && !a.m.selected[2 + vis]);
    /* And above it: back up. */
    gates_point_t above = { body.x + 10, body.y - 3 };
    pmove(&a, above);
    dispatch(&a);
    GT_ASSERT(gates_view_first_row(a.t, a.view) == 1 && gates_view_selected(a.t, a.view) == 101);
    GT_ASSERT(only(&a.m, "11"));
    pmove(&a, above);
    pmove(&a, above);
    dispatch(&a);
    GT_ASSERT(gates_view_first_row(a.t, a.view) == 0 && gates_view_selected(a.t, a.view) == 100 && only(&a.m, "1"));
    pbutton(&a, GATES_POINTER_UP, above, false, 1);
    /* A double click starts no drag; nor does a press on a check box. */
    a.rec.n = 0;
    pbutton(&a, GATES_POINTER_DOWN, at(cell_rect(&a, 2, 0), 10), false, 1);
    pbutton(&a, GATES_POINTER_UP, at(cell_rect(&a, 2, 0), 10), false, 1);
    pbutton(&a, GATES_POINTER_DOWN, at(cell_rect(&a, 2, 0), 10), false, 2);
    dispatch(&a);
    int before = requests(&a.rec);
    pmove(&a, at(cell_rect(&a, 4, 0), 10));
    pbutton(&a, GATES_POINTER_UP, at(cell_rect(&a, 4, 0), 10), false, 2);
    dispatch(&a);
    GT_ASSERT(requests(&a.rec) == before && only(&a.m, "001"));
    bool was = a.m.rows[2].done;
    pbutton(&a, GATES_POINTER_DOWN, at(cell_rect(&a, 2, 1), 4), false, 1); /* the selected row's box */
    dispatch(&a);
    GT_ASSERT(a.m.rows[2].done != was);
    before = requests(&a.rec);
    pmove(&a, at(cell_rect(&a, 5, 0), 10));
    pbutton(&a, GATES_POINTER_UP, at(cell_rect(&a, 5, 0), 10), false, 1);
    dispatch(&a);
    GT_ASSERT(requests(&a.rec) == before);
    free_app(&a);
    /* Fewer rows than fit: below the last row, inside the body, is the last row. */
    make_multi(&a, 3);
    gates_rect_t b3 = gates_view_part_rect(a.t, a.view, GATES_VIEW_PART_BODY, 0);
    GT_ASSERT(gates_view_visible_rows(a.t, a.view) > 3);
    pbutton(&a, GATES_POINTER_DOWN, at(cell_rect(&a, 0, 0), 10), false, 1);
    pmove(&a, (gates_point_t){ b3.x + 10, b3.y + b3.h - 2 });
    pbutton(&a, GATES_POINTER_UP, (gates_point_t){ b3.x + 10, b3.y + b3.h - 2 }, false, 1);
    dispatch(&a);
    GT_ASSERT(only(&a.m, "111") && gates_view_selected(a.t, a.view) == 102);
    /* A new model during a drag ends it. */
    pbutton(&a, GATES_POINTER_DOWN, at(cell_rect(&a, 0, 0), 10), false, 1);
    gates_rows_model_t mb = bind(&a.m, true);
    mb.next_selected = m_next_sel;
    GT_ASSERT_OK(gates_view_set_model(a.t, a.view, &mb));
    layout(a.t);
    dispatch(&a);
    before = requests(&a.rec);
    pmove(&a, at(cell_rect(&a, 2, 0), 10));
    dispatch(&a);
    GT_ASSERT(requests(&a.rec) == before);
    pbutton(&a, GATES_POINTER_UP, at(cell_rect(&a, 2, 0), 10), false, 1);
    free_app(&a);
}

typedef struct store_app_t {
    gates_selection_t *sel;
    gates_u64 n;
    gates_err_t last;
} store_app_t;

static gates_u64 s_count(void *u) { return ((store_app_t *)u)->n; }
static gates_item_id_t s_id_at(void *u, gates_u64 row) { return row < ((store_app_t *)u)->n ? row + 1 : 0; }
static bool s_index_of(void *u, gates_item_id_t id, gates_u64 *row) {
    if (id == 0 || id > ((store_app_t *)u)->n) return false;
    *row = id - 1;
    return true;
}
static gates_err_t s_cell(void *u, gates_item_id_t id, gates_column_id_t col, gates_cell_t *out) {
    (void)u; (void)id; (void)col;
    out->text = GATES_STR("x");
    return GATES_OK;
}
static gates_u64 s_next(void *u, gates_u64 row) { return gates_selection_next(((store_app_t *)u)->sel, row); }

static void on_store(gates_tree_t *t, const gates_event_t *ev, void *user) {
    store_app_t *s = user;
    if (ev->kind == GATES_EVENT_SELECT_REQUESTED) s->last = gates_view_apply_selection(t, ev, s->sel);
}

static void test_view_apply_selection(void) {
    store_app_t s = { .n = 1000000 };
    GT_ASSERT_OK(gates_selection_create((gates_allocator_t){0}, &s.sel));
    gates_tree_t *t;
    GT_ASSERT_OK(gates_tree_create(&(gates_tree_desc_t){0}, &t));
    GT_ASSERT_OK(gates_layout_set(t, gates_tree_root(t), GATES_LAYOUT_KIND_COLUMN));
    gates_node_t v;
    GT_ASSERT_OK(gates_view_create(t, gates_tree_root(t), &(gates_view_desc_t){ .multi_select = true }, &v));
    GT_ASSERT_OK(gates_layout_set_child_grow(t, v, 1));
    GT_ASSERT_OK(gates_widget_set_handler(t, v, on_store, &s));
    gates_rows_model_t m = { .user = &s, .count = s_count, .id_at = s_id_at, .index_of = s_index_of, .cell = s_cell,
                             .next_selected = s_next };
    GT_ASSERT_OK(gates_view_set_model(t, v, &m));
    GT_ASSERT_OK(gates_layout_run(t, (gates_size_t){ VW, VH }, be));
    gates_tree_set_focus(t, v);
    /* The ex_05 walk, with the store: Down, Shift+End, Ctrl+Home, Ctrl+Space, Ctrl+A. */
    GT_ASSERT(key(t, GATES_KEY_DOWN));
    (void)gates_tree_dispatch_events(t, 0);
    GT_ASSERT_OK(s.last);
    GT_ASSERT(gates_selection_count(s.sel) == 1 && gates_selection_contains(s.sel, 0));
    GT_ASSERT(keyc(t, GATES_KEY_END, false, true));
    (void)gates_tree_dispatch_events(t, 0);
    GT_ASSERT(gates_selection_range_count(s.sel) == 1 && gates_selection_count(s.sel) == 1000000);
    GT_ASSERT(keyc(t, GATES_KEY_HOME, true, false) && keyc(t, GATES_KEY_SPACE, true, false));
    (void)gates_tree_dispatch_events(t, 0);
    GT_ASSERT(!gates_selection_contains(s.sel, 0) && gates_selection_next(s.sel, 0) == 1);
    GT_ASSERT(keyc(t, GATES_KEY_A, true, false));
    (void)gates_tree_dispatch_events(t, 0);
    GT_ASSERT(gates_selection_count(s.sel) == 1000000 && gates_selection_range_count(s.sel) == 1);
    /* What the view paints comes from the store (asked through next_selected). */
    gates_access_info_t info;
    GT_ASSERT_OK(gates_access_info(t, v, 1, &info));
    GT_ASSERT(info.states & GATES_ACCESS_SELECTED);
    /* A request whose rows are gone changes nothing; other events are refused. */
    gates_event_t ev = { .kind = GATES_EVENT_SELECT_REQUESTED, .source = v, .item = 5, .anchor = 999999999,
                         .result = GATES_SELECT_RANGE };
    GT_ASSERT_OK(gates_view_apply_selection(t, &ev, s.sel)); /* the anchor is gone: row 4 alone */
    GT_ASSERT(gates_selection_count(s.sel) == 1 && gates_selection_contains(s.sel, 4));
    ev.item = 2000000;
    GT_ASSERT(gates_view_apply_selection(t, &ev, s.sel) == PROVEN_ERR_NOT_FOUND);
    ev.item = 0;
    GT_ASSERT(gates_view_apply_selection(t, &ev, s.sel) == PROVEN_ERR_NOT_FOUND);
    ev.item = 5;
    ev.source = gates_tree_root(t);
    GT_ASSERT(gates_view_apply_selection(t, &ev, s.sel) == PROVEN_ERR_NOT_FOUND);
    ev.source = v;
    ev.kind = GATES_EVENT_VALUE_CHANGED;
    GT_ASSERT(gates_view_apply_selection(t, &ev, s.sel) == PROVEN_ERR_INVALID_ARG);
    GT_ASSERT(gates_view_apply_selection(nullptr, &ev, s.sel) == PROVEN_ERR_INVALID_ARG);
    ev.kind = GATES_EVENT_SELECT_REQUESTED;
    GT_ASSERT(gates_view_apply_selection(t, nullptr, s.sel) == PROVEN_ERR_INVALID_ARG);
    GT_ASSERT(gates_view_apply_selection(t, &ev, nullptr) == PROVEN_ERR_INVALID_ARG);
    GT_ASSERT(gates_selection_count(s.sel) == 1 && gates_selection_contains(s.sel, 4));
    /* It repaints: the view is marked dirty. */
    gates_tree_clear_dirty(t, GATES_TREE_DIRTY_PAINT);
    ev.item = 8;
    ev.result = GATES_SELECT_ONE;
    GT_ASSERT_OK(gates_view_apply_selection(t, &ev, s.sel));
    GT_ASSERT((gates_tree_dirty(t) & GATES_TREE_DIRTY_PAINT) != 0 && gates_selection_contains(s.sel, 7));
    gates_tree_destroy(t);
    gates_selection_destroy(s.sel);
}

/* -- edits across scrolling and model changes ---------------------------------------------- */

static void test_scroll_and_model(void) {
    app_t a;
    make_app(&a, 40, true);
    gates_node_t ed = gates_view_editor(a.t, a.view);
    /* An edit on a row below the fold scrolls it into view. */
    GT_ASSERT_OK(gates_view_edit(a.t, a.view, 130, C_NAME));
    gates_u64 first = gates_view_first_row(a.t, a.view);
    GT_ASSERT(first <= 30 && 30 < first + gates_view_visible_rows(a.t, a.view));
    layout(a.t);
    gates_rect_t er = gates_node_layout_rect(a.t, ed);
    GT_ASSERT(er.y == cell_rect(&a, 30, 0).y);
    /* The wheel commits first, then scrolls. */
    type(a.t, "w");
    gates_pointer_event_t w = { .action = GATES_POINTER_WHEEL, .pos = at(cell_rect(&a, first, 4), 5), .wheel = { 0, 1 } };
    (void)gates_input_pointer(a.t, &w);
    GT_ASSERT(strcmp(a.m.rows[30].name, "w") == 0);
    GT_ASSERT(!gates_view_editing(a.t, a.view, nullptr, nullptr));
    GT_ASSERT(gates_view_first_row(a.t, a.view) < first);
    /* A model change that keeps the row keeps the edit, placed again. */
    GT_ASSERT_OK(gates_view_edit(a.t, a.view, 105, C_NAME));
    memmove(&a.m.ids[1], &a.m.ids[0], 39 * sizeof a.m.ids[0]);
    memmove(&a.m.rows[1], &a.m.rows[0], 39 * sizeof a.m.rows[0]);
    a.m.ids[0] = 500;
    snprintf(a.m.rows[0].name, sizeof a.m.rows[0].name, "top");
    GT_ASSERT_OK(gates_view_model_changed(a.t, a.view));
    GT_ASSERT(gates_view_editing(a.t, a.view, nullptr, nullptr));
    layout(a.t);
    gates_u64 row = 0;
    GT_ASSERT(m_index_of(&a.m, 105, &row) && row == 6);
    GT_ASSERT(gates_node_layout_rect(a.t, ed).y == cell_rect(&a, 6, 0).y);
    /* A change that removes the row cancels the edit. */
    a.m.ids[6] = 999;
    GT_ASSERT_OK(gates_view_model_changed(a.t, a.view));
    GT_ASSERT(!gates_view_editing(a.t, a.view, nullptr, nullptr));
    GT_ASSERT(gates_node_hidden(a.t, ed) && focused(&a, a.view));
    GT_ASSERT(a.m.sets == 1);
    /* set_cell may change the model: the view re-reads it. */
    a.m.remove_on_set = true;
    gates_u64 n = a.m.n;
    GT_ASSERT_OK(gates_view_edit(a.t, a.view, 101, C_NAME));
    type(a.t, "z");
    GT_ASSERT(key(a.t, GATES_KEY_ENTER));
    GT_ASSERT(a.m.n == n - 1);
    layout(a.t);
    gates_rect_t last = gates_view_part_rect(a.t, a.view, GATES_VIEW_PART_ROW, n - 1);
    GT_ASSERT(last.w == 0);
    a.m.remove_on_set = false;
    /* Binding another model, or disabling the view, cancels an open edit. */
    GT_ASSERT_OK(gates_view_edit(a.t, a.view, 102, C_NAME));
    type(a.t, "q");
    gates_rows_model_t mb = bind(&a.m, true);
    GT_ASSERT_OK(gates_view_set_model(a.t, a.view, &mb));
    GT_ASSERT(!gates_view_editing(a.t, a.view, nullptr, nullptr) && gates_node_hidden(a.t, ed));
    GT_ASSERT(focused(&a, a.view));
    GT_ASSERT_OK(gates_view_edit(a.t, a.view, 102, C_NAME));
    type(a.t, "q");
    int sets = a.m.sets;
    GT_ASSERT_OK(gates_widget_set_disabled(a.t, a.view, true));
    GT_ASSERT(!gates_view_editing(a.t, a.view, nullptr, nullptr) && a.m.sets == sets);
    GT_ASSERT_OK(gates_widget_set_disabled(a.t, a.view, false));
    /* An edit scrolls its column into view: left to an edge, or right until it fits. */
    gates_rect_t body = gates_view_part_rect(a.t, a.view, GATES_VIEW_PART_BODY, 0);
    GT_ASSERT_OK(gates_view_set_column_width(a.t, a.view, C_NAME, 700));
    layout(a.t);
    GT_ASSERT(gates_view_scroll_x(a.t, a.view) == 0);
    GT_ASSERT_OK(gates_view_edit(a.t, a.view, 102, C_FILE));
    layout(a.t);
    er = gates_node_layout_rect(a.t, ed);
    GT_ASSERT(gates_view_scroll_x(a.t, a.view) == 700 + 60 + 120 + 120 - body.w);
    GT_ASSERT(er.x + er.w == body.x + body.w && er.w == 120 - 4 - 16);
    GT_ASSERT_OK(gates_view_edit(a.t, a.view, 102, C_NAME)); /* wider than the view: its left edge */
    layout(a.t);
    er = gates_node_layout_rect(a.t, ed);
    GT_ASSERT(gates_view_scroll_x(a.t, a.view) == 0 && er.x == body.x && er.w == body.w);
    /* Scrolled away sideways by the program: the editor shrinks to nothing, never stale. */
    GT_ASSERT_OK(gates_view_edit(a.t, a.view, 102, C_FILE));
    GT_ASSERT_OK(gates_view_set_column_width(a.t, a.view, C_NAME, 2000));
    layout(a.t);
    er = gates_node_layout_rect(a.t, ed);
    GT_ASSERT(er.w == 0 || (er.x >= body.x && er.x + er.w <= body.x + body.w));
    GT_ASSERT_OK(gates_view_end_edit(a.t, a.view, false));
    free_app(&a);
}

/* -- allocation failures ------------------------------------------------------------------ */

typedef struct fail_alloc_t {
    gates_allocator_t inner;
    int left;                    /* allocations that succeed before failing; -1 = never fail */
} fail_alloc_t;

static proven_result_mem_mut_t fa_alloc(void *ctx, proven_size_t size, proven_size_t align) {
    fail_alloc_t *f = ctx;
    if (f->left == 0) return (proven_result_mem_mut_t){ .err = PROVEN_ERR_NOMEM };
    if (f->left > 0) f->left--;
    return f->inner.alloc_fn(f->inner.ctx, size, align);
}
static proven_result_mem_mut_t fa_realloc(void *ctx, void *p, proven_size_t os, proven_size_t ns,
                                          proven_size_t align) {
    fail_alloc_t *f = ctx;
    if (f->left == 0) return (proven_result_mem_mut_t){ .err = PROVEN_ERR_NOMEM };
    if (f->left > 0) f->left--;
    return f->inner.realloc_fn(f->inner.ctx, p, os, ns, align);
}
static void fa_free(void *ctx, void *p) {
    fail_alloc_t *f = ctx;
    f->inner.free_fn(f->inner.ctx, p);
}

static void test_create_failures(void) {
    make_cols(nullptr);
    bool succeeded = false;
    for (int k = 0; k < 64 && !succeeded; k++) {
        fail_alloc_t f = { .inner = proven_heap_allocator(), .left = -1 };
        gates_allocator_t al = { .ctx = &f, .alloc_fn = fa_alloc, .realloc_fn = fa_realloc, .free_fn = fa_free };
        gates_tree_t *t = nullptr;
        GT_ASSERT_OK(gates_tree_create(&(gates_tree_desc_t){ .allocator = al }, &t));
        gates_u32 before = gates_node_child_count(t, gates_tree_root(t));
        f.left = k;
        gates_node_t v = GATES_NODE_NULL;
        gates_err_t err = gates_view_create(t, gates_tree_root(t), &(gates_view_desc_t){ .columns = cols, .column_count = 6 }, &v);
        f.left = -1;
        if (gates_is_ok(err)) {
            succeeded = true;
            GT_ASSERT(!gates_node_eq(gates_view_editor(t, v), GATES_NODE_NULL));
        } else {
            GT_ASSERT(err == PROVEN_ERR_NOMEM);
            GT_ASSERT(gates_node_eq(v, GATES_NODE_NULL));
            GT_ASSERT(gates_node_child_count(t, gates_tree_root(t)) == before); /* nothing left */
        }
        gates_tree_destroy(t); /* ASan: nothing leaked either way */
    }
    GT_ASSERT(succeeded);
}

/* -- choosing and ordering columns ------------------------------------------------ */

static void test_hide_and_move(void) {
    app_t a;
    make_app(&a, 6, true);
    gates_rect_t h_prog = gates_view_part_rect(a.t, a.view, GATES_VIEW_PART_HEADER, 2);
    GT_ASSERT(gates_view_set_column_hidden(a.t, a.view, 77, true) == PROVEN_ERR_INVALID_ARG);
    GT_ASSERT(!gates_view_column_hidden(a.t, a.view, C_DONE));
    /* Hiding Done: no header cell, the columns after it move left by its width. */
    GT_ASSERT_OK(gates_view_set_column_hidden(a.t, a.view, C_DONE, true));
    GT_ASSERT_OK(gates_view_set_column_hidden(a.t, a.view, C_DONE, true)); /* again: no change */
    GT_ASSERT(gates_view_column_hidden(a.t, a.view, C_DONE));
    layout(a.t);
    GT_ASSERT(gates_view_part_rect(a.t, a.view, GATES_VIEW_PART_HEADER, 1).w == 0);
    GT_ASSERT(gates_view_part_rect(a.t, a.view, GATES_VIEW_PART_HEADER, 2).x == h_prog.x - 60);
    gates_draw_list_t dl;
    GT_ASSERT_OK(gates_draw_list_init(&dl, (gates_allocator_t){0}, 0));
    GT_ASSERT_OK(gates_paint_tree(a.t, &dl, theme, be));
    GT_ASSERT(find_text(&dl, "Done", 0) == nullptr && find_text(&dl, "yes", 0) == nullptr);
    GT_ASSERT(find_text(&dl, "Progress", 0) != nullptr);
    /* Assistive technology sees five columns; the second cell is now Progress's text. */
    gates_access_info_t info;
    GT_ASSERT_OK(gates_access_info(a.t, a.view, 0, &info));
    GT_ASSERT(info.column_count == 5);
    GT_ASSERT_OK(gates_access_info(a.t, a.view, 101, &info));
    GT_ASSERT(info.column_count == 5);
    GT_ASSERT(str_is(info.name, "row1, pct, f1.txt, note, note")); /* Done's "yes" is left out */
    /* A double click where Done was now lands on Progress (not editable): it activates. */
    gates_rect_t pc = cell_rect(&a, 1, 2);
    click(a.t, at(pc, 10), 1);
    click(a.t, at(pc, 10), 2);
    GT_ASSERT(!gates_view_editing(a.t, a.view, nullptr, nullptr));
    /* Hiding Progress: a double click on File's cell edits File, not the hidden column before it. */
    GT_ASSERT_OK(gates_view_set_column_hidden(a.t, a.view, C_PROG, true));
    layout(a.t);
    gates_rect_t fcell = cell_rect(&a, 1, 3);
    click(a.t, at(fcell, 30), 2);
    gates_column_id_t ecol = 0;
    GT_ASSERT(gates_view_editing(a.t, a.view, nullptr, &ecol) && ecol == C_FILE);
    GT_ASSERT_OK(gates_view_end_edit(a.t, a.view, false));
    GT_ASSERT_OK(gates_view_set_column_hidden(a.t, a.view, C_PROG, false));
    layout(a.t);
    /* Space finds no shown check column. */
    gates_tree_set_focus(a.t, a.view);
    gates_key_event_t sp = { .key = GATES_KEY_SPACE, .down = true };
    GT_ASSERT(!gates_input_key(a.t, &sp));
    sp.down = false;
    (void)gates_input_key(a.t, &sp);
    /* The last shown column stays. */
    GT_ASSERT_OK(gates_view_set_column_hidden(a.t, a.view, C_NAME, true));
    GT_ASSERT_OK(gates_view_set_column_hidden(a.t, a.view, C_PROG, true));
    GT_ASSERT_OK(gates_view_set_column_hidden(a.t, a.view, C_FILE, true));
    GT_ASSERT_OK(gates_view_set_column_hidden(a.t, a.view, C_NOTE, true));
    GT_ASSERT(gates_view_set_column_hidden(a.t, a.view, C_OWN, true) == PROVEN_ERR_INVALID_STATE);
    GT_ASSERT(!gates_view_column_hidden(a.t, a.view, C_OWN));
    GT_ASSERT(!key(a.t, GATES_KEY_F2)); /* no shown editable column */
    GT_ASSERT(gates_view_edit(a.t, a.view, 101, C_NAME) == PROVEN_ERR_INVALID_ARG); /* hidden */
    for (gates_column_id_t c = C_NAME; c <= C_NOTE; c++) GT_ASSERT_OK(gates_view_set_column_hidden(a.t, a.view, c, false));
    /* Hiding the column being edited cancels the edit, without asking the model. */
    GT_ASSERT_OK(gates_view_edit(a.t, a.view, 101, C_FILE));
    type(a.t, "gone");
    GT_ASSERT_OK(gates_view_set_column_hidden(a.t, a.view, C_FILE, true));
    GT_ASSERT(!gates_view_editing(a.t, a.view, nullptr, nullptr) && a.m.sets == 0);
    GT_ASSERT(focused(&a, a.view));
    GT_ASSERT_OK(gates_view_set_column_hidden(a.t, a.view, C_FILE, false));
    /* Moving: positions count every column; the others keep their order. */
    GT_ASSERT(gates_view_move_column(a.t, a.view, C_NAME, 6) == PROVEN_ERR_INVALID_ARG);
    GT_ASSERT(gates_view_move_column(a.t, a.view, 77, 0) == PROVEN_ERR_INVALID_ARG);
    GT_ASSERT_OK(gates_view_move_column(a.t, a.view, C_FILE, 0));
    GT_ASSERT_OK(gates_view_move_column(a.t, a.view, C_FILE, 0)); /* already there */
    GT_ASSERT_OK(gates_view_move_column(a.t, a.view, C_NAME, 5));
    gates_column_id_t want[6] = { C_FILE, C_DONE, C_PROG, C_NOTE, C_OWN, C_NAME };
    for (gates_u32 i = 0; i < 6; i++) GT_ASSERT(gates_view_column_at(a.t, a.view, i) == want[i]);
    GT_ASSERT(gates_view_column_at(a.t, a.view, 6) == 0);
    GT_ASSERT(gates_view_column_at(a.t, gates_tree_root(a.t), 0) == 0);
    layout(a.t);
    gates_rect_t h0 = gates_view_part_rect(a.t, a.view, GATES_VIEW_PART_HEADER, 0);
    gates_rect_t body = gates_view_part_rect(a.t, a.view, GATES_VIEW_PART_BODY, 0);
    GT_ASSERT(h0.x == body.x && h0.w == 120);
    /* F2 now edits File, the first editable text column in order; the editor follows a move. */
    gates_tree_set_focus(a.t, a.view);
    GT_ASSERT_OK(gates_view_set_selected(a.t, a.view, 100));
    GT_ASSERT(key(a.t, GATES_KEY_F2));
    gates_column_id_t col = 0;
    GT_ASSERT(gates_view_editing(a.t, a.view, nullptr, &col) && col == C_FILE);
    GT_ASSERT_OK(gates_view_move_column(a.t, a.view, C_FILE, 2));
    GT_ASSERT(gates_view_editing(a.t, a.view, nullptr, nullptr));
    layout(a.t);
    gates_rect_t er = gates_node_layout_rect(a.t, gates_view_editor(a.t, a.view));
    GT_ASSERT(er.x == cell_rect(&a, 0, 2).x + 4 + 16);
    GT_ASSERT_OK(gates_view_end_edit(a.t, a.view, false));
    /* A list has no columns to choose. */
    gates_node_t list;
    GT_ASSERT_OK(gates_view_create(a.t, gates_tree_root(a.t), &(gates_view_desc_t){0}, &list));
    GT_ASSERT(gates_view_set_column_hidden(a.t, list, 0, true) == PROVEN_ERR_INVALID_ARG);
    GT_ASSERT(gates_view_move_column(a.t, list, 0, 0) == PROVEN_ERR_INVALID_ARG);
    GT_ASSERT(gates_view_open_column_menu(a.t, a.view, (gates_point_t){ 0, 0 }, nullptr) == PROVEN_ERR_INVALID_ARG);
    gates_draw_list_deinit(&dl);
    free_app(&a);
}

/* Trees: the marks and indentation live in the first shown column. */
static gates_err_t t_row_info(void *u, gates_item_id_t id, gates_row_info_t *out) {
    (void)u;
    *out = (gates_row_info_t){ .depth = id == 101 ? 1u : 0u, .expandable = id == 100, .expanded = true,
                               .parent = id == 101 ? 100 : 0 };
    return GATES_OK;
}

static void test_tree_first_column(void) {
    gates_tree_t *t = nullptr;
    GT_ASSERT_OK(gates_tree_create(&(gates_tree_desc_t){0}, &t));
    model_t m;
    fill(&m, 2);
    gates_column_desc_t tc[] = { { .id = C_NAME, .label = GATES_STR_INIT("Name"), .width = 100, .editable = true },
                                 { .id = C_NOTE, .label = GATES_STR_INIT("Note"), .width = 100, .editable = true } };
    gates_node_t v;
    GT_ASSERT_OK(gates_layout_set(t, gates_tree_root(t), GATES_LAYOUT_KIND_COLUMN));
    GT_ASSERT_OK(gates_view_create(t, gates_tree_root(t), &(gates_view_desc_t){ .columns = tc, .column_count = 2, .header = true, .tree = true }, &v));
    GT_ASSERT_OK(gates_layout_set_child_grow(t, v, 1));
    gates_rows_model_t mb = bind(&m, true);
    mb.row_info = t_row_info;
    GT_ASSERT_OK(gates_view_set_model(t, v, &mb));
    GT_ASSERT_OK(gates_view_set_column_hidden(t, v, C_NAME, true));
    GT_ASSERT_OK(gates_layout_run(t, (gates_size_t){ VW, VH }, be));
    gates_draw_list_t dl;
    GT_ASSERT_OK(gates_draw_list_init(&dl, (gates_allocator_t){0}, 0));
    GT_ASSERT_OK(gates_paint_tree(t, &dl, theme, be));
    gates_rect_t r1 = gates_view_part_rect(t, v, GATES_VIEW_PART_ROW, 1);
    const gates_draw_cmd_t *note = find_text(&dl, "note", r1.y);
    GT_ASSERT(note != nullptr && note->rect.x == r1.x + 4 + GATES_VIEW_INDENT * 2); /* depth 1, now in Note */
    /* The editor on the tree column starts after the indentation too. */
    GT_ASSERT_OK(gates_view_edit(t, v, 101, C_NOTE));
    GT_ASSERT_OK(gates_layout_run(t, (gates_size_t){ VW, VH }, be));
    gates_rect_t er = gates_node_layout_rect(t, gates_view_editor(t, v));
    GT_ASSERT(er.x == r1.x + GATES_VIEW_INDENT * 2 && er.w == 100 - GATES_VIEW_INDENT * 2);
    /* A press on the mark in the shown first column asks to close the row. */
    rec_t rec = {0};
    GT_ASSERT_OK(gates_widget_set_handler(t, v, record, &rec));
    gates_rect_t r0 = gates_view_part_rect(t, v, GATES_VIEW_PART_ROW, 0);
    pointer(t, GATES_POINTER_DOWN, (gates_point_t){ r0.x + 4 + 8, r0.y + r0.h / 2 }, 1);
    pointer(t, GATES_POINTER_UP, (gates_point_t){ r0.x + 4 + 8, r0.y + r0.h / 2 }, 1);
    (void)gates_tree_dispatch_events(t, 0);
    GT_ASSERT(count_kind(&rec, GATES_EVENT_EXPAND_REQUESTED) == 1);
    gates_draw_list_deinit(&dl);
    gates_tree_destroy(t);
}

/* -- the header menu ------------------------------------------------------------------------ */

typedef struct count_alloc_t {
    gates_allocator_t inner;
    long live;
} count_alloc_t;

static proven_result_mem_mut_t ca_alloc(void *ctx, proven_size_t size, proven_size_t align) {
    count_alloc_t *c = ctx;
    proven_result_mem_mut_t r = c->inner.alloc_fn(c->inner.ctx, size, align);
    if (proven_is_ok(r.err)) c->live++;
    return r;
}
static proven_result_mem_mut_t ca_realloc(void *ctx, void *p, proven_size_t os, proven_size_t ns, proven_size_t align) {
    count_alloc_t *c = ctx;
    proven_result_mem_mut_t r = c->inner.realloc_fn(c->inner.ctx, p, os, ns, align);
    if (proven_is_ok(r.err) && p == nullptr) c->live++;
    return r;
}
static void ca_free(void *ctx, void *p) {
    count_alloc_t *c = ctx;
    if (p != nullptr) c->live--;
    c->inner.free_fn(c->inner.ctx, p);
}

static void test_column_menu(void) {
    make_cols(nullptr);
    gates_tree_t *t = nullptr;
    GT_ASSERT_OK(gates_tree_create(&(gates_tree_desc_t){0}, &t));
    gates_node_t root = gates_tree_root(t), v;
    GT_ASSERT_OK(gates_layout_set(t, root, GATES_LAYOUT_KIND_COLUMN));
    /* Every column needs a label for its entry. */
    gates_column_desc_t nolabel[] = { { .id = 1 } };
    GT_ASSERT(gates_view_create(t, root, &(gates_view_desc_t){ .columns = nolabel, .column_count = 1, .column_menu = true }, &v) ==
              PROVEN_ERR_INVALID_ARG);
    GT_ASSERT_OK(gates_view_create(t, root, &(gates_view_desc_t){ .columns = cols, .column_count = 6, .header = true, .column_menu = true }, &v));
    GT_ASSERT_OK(gates_layout_set_child_grow(t, v, 1));
    model_t m;
    fill(&m, 4);
    gates_rows_model_t mb = bind(&m, true);
    GT_ASSERT_OK(gates_view_set_model(t, v, &mb));
    layout(t);
    /* A right press in the rows opens nothing; on the header, the menu with an entry per column. */
    gates_rect_t row = gates_view_part_rect(t, v, GATES_VIEW_PART_ROW, 0);
    gates_pointer_event_t rp = { .action = GATES_POINTER_DOWN, .button = GATES_BUTTON_RIGHT, .pos = at(row, 10) };
    (void)gates_input_pointer(t, &rp);
    GT_ASSERT(gates_tree_overlay_count(t) == 0);
    rp.pos = at(gates_view_part_rect(t, v, GATES_VIEW_PART_HEADER, 1), 5);
    GT_ASSERT(gates_node_eq(gates_input_pointer(t, &rp), v));
    GT_ASSERT(gates_tree_overlay_count(t) == 1);
    gates_tree_dismiss_menus(t); /* the same menu, reopened to get its node */
    (void)gates_tree_dispatch_events(t, 0);
    gates_node_t menu = GATES_NODE_NULL;
    GT_ASSERT_OK(gates_view_open_column_menu(t, v, rp.pos, &menu));
    GT_ASSERT(gates_access_item_count(t, menu) == 6);
    for (gates_u32 i = 0; i < 6; i++) GT_ASSERT(gates_access_item_at(t, menu, i) == cols[i].id);
    GT_ASSERT(gates_command_checked(t, v, C_DONE));
    /* Choosing Done hides it; its entry is unchecked next time. */
    GT_ASSERT_OK(gates_access_invoke(t, menu, C_DONE));
    (void)gates_tree_dispatch_events(t, 0);
    GT_ASSERT(gates_view_column_hidden(t, v, C_DONE));
    GT_ASSERT(!gates_command_checked(t, v, C_DONE));
    GT_ASSERT(gates_tree_overlay_count(t) == 0);
    /* The last shown column's entry is disabled. */
    for (gates_column_id_t c = C_NAME; c <= C_NOTE; c++) (void)gates_view_set_column_hidden(t, v, c, true);
    GT_ASSERT(gates_view_column_hidden(t, v, C_NOTE) && !gates_view_column_hidden(t, v, C_OWN));
    GT_ASSERT(!gates_command_enabled(t, v, C_OWN) && gates_command_enabled(t, v, C_NAME));
    GT_ASSERT_OK(gates_view_set_column_hidden(t, v, C_NAME, false));
    GT_ASSERT(gates_command_enabled(t, v, C_OWN));
    /* Shift+F10 on the view opens it too (F10 alone does not). */
    gates_tree_set_focus(t, v);
    gates_key_event_t f10 = { .key = GATES_KEY_F10, .down = true };
    GT_ASSERT(!gates_input_key(t, &f10));
    GT_ASSERT(gates_tree_overlay_count(t) == 0);
    gates_key_event_t sf10 = { .key = GATES_KEY_F10, .down = true, .shift = true };
    GT_ASSERT(gates_input_key(t, &sf10));
    GT_ASSERT(gates_tree_overlay_count(t) == 1);
    gates_tree_dismiss_menus(t);
    (void)gates_tree_dispatch_events(t, 0);
    /* The program opens it for a "Columns" command. */
    gates_node_t opened = GATES_NODE_NULL;
    GT_ASSERT_OK(gates_view_open_column_menu(t, v, (gates_point_t){ 10, 10 }, &opened));
    GT_ASSERT(gates_node_kind(t, opened) == GATES_NODE_MENU);
    gates_tree_dismiss_menus(t);
    (void)gates_tree_dispatch_events(t, 0);
    /* Disabled: a right press on the header opens nothing. */
    GT_ASSERT_OK(gates_widget_set_disabled(t, v, true));
    (void)gates_input_pointer(t, &rp);
    GT_ASSERT(gates_tree_overlay_count(t) == 0);
    gates_tree_destroy(t);

    /* Without column_menu: Shift+F10 is not the view's, a right press opens nothing. */
    app_t a;
    make_app(&a, 3, true);
    gates_tree_set_focus(a.t, a.view);
    GT_ASSERT(!gates_input_key(a.t, &sf10));
    rp.pos = at(gates_view_part_rect(a.t, a.view, GATES_VIEW_PART_HEADER, 0), 5);
    (void)gates_input_pointer(a.t, &rp);
    GT_ASSERT(gates_tree_overlay_count(a.t) == 0);
    free_app(&a);

    /* The menu's commands go with the view: nothing stays allocated after it is destroyed. */
    count_alloc_t ca = { .inner = proven_heap_allocator() };
    gates_allocator_t al = { .ctx = &ca, .alloc_fn = ca_alloc, .realloc_fn = ca_realloc, .free_fn = ca_free };
    GT_ASSERT_OK(gates_tree_create(&(gates_tree_desc_t){ .allocator = al }, &t));
    long base = -1;
    for (int round = 0; round < 3; round++) {
        GT_ASSERT_OK(gates_view_create(t, gates_tree_root(t), &(gates_view_desc_t){ .columns = cols, .column_count = 6, .column_menu = true }, &v));
        GT_ASSERT_OK(gates_node_destroy(t, v));
        GT_ASSERT_OK(gates_tree_flush_destroys(t));
        if (round == 0) base = ca.live; /* the pools have grown once */
    }
    GT_ASSERT(ca.live == base);
    gates_tree_destroy(t);
    GT_ASSERT(ca.live == 0);
}

/* -- the sort mark (0.16.0, T075) --------------------------------------------------------------- */

/* The mark's rows in header cell hc: the widths of the 1-unit-high MARK rects (0.17.0, the UI guide's orange
 * for sort marks; PANEL_FG before) at the cell's right end, top to bottom (0 when there is none). */
static int mark_rows(app_t *a, gates_rect_t hc, gates_i32 widths[8]) {
    gates_draw_list_t dl;
    GT_ASSERT_OK(gates_draw_list_init(&dl, (gates_allocator_t){0}, 0));
    layout(a->t);
    GT_ASSERT_OK(gates_paint_tree(a->t, &dl, theme, be));
    gates_color_t fg = gates_theme_color(theme, GATES_COLOR_MARK);
    int n = 0;
    for (gates_u32 i = 0; i < gates_draw_list_len(&dl); i++) {
        const gates_draw_cmd_t *c = gates_draw_list_at(&dl, i);
        if (c->kind == GATES_DRAW_RECT && c->rect.h == 1 && c->color.r == fg.r && c->color.g == fg.g &&
            c->color.b == fg.b && c->rect.x > hc.x + hc.w / 2 && c->rect.x + c->rect.w <= hc.x + hc.w &&
            c->rect.y >= hc.y && c->rect.y < hc.y + hc.h && n < 8) {
            widths[n++] = c->rect.w;
        }
    }
    gates_draw_list_deinit(&dl);
    return n;
}

static void test_sort_mark(void) {
    app_t a;
    make_app(&a, 3, true);
    gates_sort_dir_t dir = GATES_SORT_ASCENDING;
    GT_ASSERT(gates_view_sort(a.t, a.view, &dir) == 0 && dir == GATES_SORT_NONE);
    GT_ASSERT(gates_view_set_sort(a.t, a.view, 77, GATES_SORT_ASCENDING) == PROVEN_ERR_INVALID_ARG);
    GT_ASSERT(gates_view_set_sort(a.t, a.view, C_NAME, (gates_sort_dir_t)7) == PROVEN_ERR_INVALID_ARG);
    gates_rect_t hc = gates_view_part_rect(a.t, a.view, GATES_VIEW_PART_HEADER, 0);
    gates_i32 w[8];
    GT_ASSERT(mark_rows(&a, hc, w) == 0);
    /* Ascending: a triangle pointing up (narrow on top). */
    GT_ASSERT_OK(gates_view_set_sort(a.t, a.view, C_NAME, GATES_SORT_ASCENDING));
    GT_ASSERT(gates_view_sort(a.t, a.view, &dir) == C_NAME && dir == GATES_SORT_ASCENDING);
    GT_ASSERT(mark_rows(&a, hc, w) == 4 && w[0] == 1 && w[1] == 3 && w[3] == 7);
    gates_access_info_t info;
    GT_ASSERT_OK(gates_access_info(a.t, a.view, 0, &info));
    GT_ASSERT(str_is(info.item_status, "Sorted by Name, ascending"));
    /* Descending: pointing down. Another column moves the mark. */
    GT_ASSERT_OK(gates_view_set_sort(a.t, a.view, C_NAME, GATES_SORT_DESCENDING));
    GT_ASSERT(mark_rows(&a, hc, w) == 4 && w[0] == 7 && w[3] == 1);
    GT_ASSERT_OK(gates_access_info(a.t, a.view, 0, &info));
    GT_ASSERT(str_is(info.item_status, "Sorted by Name, descending"));
    GT_ASSERT_OK(gates_view_set_sort(a.t, a.view, C_FILE, GATES_SORT_ASCENDING));
    GT_ASSERT(mark_rows(&a, hc, w) == 0);
    GT_ASSERT(mark_rows(&a, gates_view_part_rect(a.t, a.view, GATES_VIEW_PART_HEADER, 3), w) == 4);
    /* A header click only asks; the mark stays until the program sets it. */
    a.rec.n = 0;
    click(a.t, at(hc, 10), 1);
    dispatch(&a);
    GT_ASSERT(count_kind(&a.rec, GATES_EVENT_SORT_REQUESTED) == 1 && a.rec.result[a.rec.n - 1] == C_NAME);
    GT_ASSERT(gates_view_sort(a.t, a.view, nullptr) == C_FILE);
    /* Saved on its own line; loaded back; a version without it skips the line. */
    GT_ASSERT_OK(gates_node_set_automation_id(a.t, a.view, GATES_STR("files")));
    char text[512];
    gates_usize_t need = 0;
    GT_ASSERT_OK(gates_state_save(a.t, (gates_u8 *)text, sizeof text - 1, &need));
    text[need] = 0;
    GT_ASSERT(strstr(text, "\nsort 4:a files\n") != nullptr);
    /* Cleared: no mark, no status, no line. */
    GT_ASSERT_OK(gates_view_set_sort(a.t, a.view, 0, GATES_SORT_ASCENDING));
    GT_ASSERT(gates_view_sort(a.t, a.view, &dir) == 0 && dir == GATES_SORT_NONE);
    GT_ASSERT(mark_rows(&a, gates_view_part_rect(a.t, a.view, GATES_VIEW_PART_HEADER, 3), w) == 0);
    GT_ASSERT_OK(gates_access_info(a.t, a.view, 0, &info));
    GT_ASSERT(info.item_status.size == 0);
    char empty[512];
    GT_ASSERT_OK(gates_state_save(a.t, (gates_u8 *)empty, sizeof empty - 1, &need));
    empty[need] = 0;
    GT_ASSERT(strstr(empty, "sort ") == nullptr);
    gates_u32 applied = 0;
    GT_ASSERT_OK(gates_state_load(a.t, (gates_str_t){ (const gates_u8 *)text, strlen(text) }, &applied));
    GT_ASSERT(applied == 2 && gates_view_sort(a.t, a.view, &dir) == C_FILE && dir == GATES_SORT_ASCENDING);
    const char *junk = "sort 99:a files\nsort 1:x files\nsort 1 files\nsort 0:a files\nsort :a files\n";
    GT_ASSERT_OK(gates_state_load(a.t, (gates_str_t){ (const gates_u8 *)junk, strlen(junk) }, &applied));
    GT_ASSERT(applied == 0 && gates_view_sort(a.t, a.view, nullptr) == C_FILE);
    free_app(&a);
}

/* -- saved columns -------------------------------------------------------------------------- */

static void test_column_state(void) {
    app_t a;
    make_app(&a, 3, true);
    GT_ASSERT_OK(gates_node_set_automation_id(a.t, a.view, GATES_STR("files")));
    GT_ASSERT_OK(gates_view_move_column(a.t, a.view, C_NOTE, 0));
    GT_ASSERT_OK(gates_view_set_column_hidden(a.t, a.view, C_PROG, true));
    GT_ASSERT_OK(gates_view_set_column_width(a.t, a.view, C_NAME, 150));
    char text[512];
    gates_usize_t need = 0;
    GT_ASSERT_OK(gates_state_save(a.t, (gates_u8 *)text, sizeof text - 1, &need));
    text[need] = 0;
    GT_ASSERT(strstr(text, "columns 5:80,1:150,2:60,3:120h,4:120,6:60 files\n") != nullptr);
    free_app(&a);
    /* A fresh start takes back order, widths and hidden marks. */
    make_app(&a, 3, true);
    GT_ASSERT_OK(gates_node_set_automation_id(a.t, a.view, GATES_STR("files")));
    gates_u32 applied = 0;
    GT_ASSERT_OK(gates_state_load(a.t, (gates_str_t){ (const gates_u8 *)text, need }, &applied));
    GT_ASSERT(applied == 1);
    GT_ASSERT(gates_view_column_at(a.t, a.view, 0) == C_NOTE && gates_view_column_at(a.t, a.view, 1) == C_NAME);
    GT_ASSERT(gates_view_column_hidden(a.t, a.view, C_PROG) && gates_view_column_width(a.t, a.view, C_NAME) == 150);
    /* Damaged or foreign lines are skipped; a partial line moves the named columns first. */
    const char *junk = "columns 99:50 files\n"            /* no such column */
                       "columns 1:50h,2:50h,3:50h,4:50h,5:50h,6:50h files\n" /* every column hidden */
                       "columns 1:x files\n"
                       "columns 0:50 files\n"
                       "columns 1:50,2 files\n"
                       "columns 1: files\n"
                       "columns 1:h files\n"
                       "columns 6:77,99:10,6:1 files\n";   /* applied: Own first, unknown and repeats skipped */
    GT_ASSERT_OK(gates_state_load(a.t, (gates_str_t){ (const gates_u8 *)junk, strlen(junk) }, &applied));
    GT_ASSERT(applied == 1);
    GT_ASSERT(gates_view_column_at(a.t, a.view, 0) == C_OWN && gates_view_column_width(a.t, a.view, C_OWN) == 77);
    GT_ASSERT(gates_view_column_at(a.t, a.view, 1) == C_NOTE && gates_view_column_at(a.t, a.view, 2) == C_NAME);
    GT_ASSERT(gates_view_column_hidden(a.t, a.view, C_PROG)); /* not named: kept */
    /* The 0.5 format (widths by position) still loads. */
    const char *old = "columns 10,20,30,40,50,60 files\n";
    GT_ASSERT_OK(gates_state_load(a.t, (gates_str_t){ (const gates_u8 *)old, strlen(old) }, &applied));
    GT_ASSERT(applied == 1); /* order Own, Note, Name, Done, Progress, File */
    GT_ASSERT(gates_view_column_width(a.t, a.view, C_NAME) == 30 && gates_view_column_width(a.t, a.view, C_FILE) == 60);
    GT_ASSERT(gates_view_column_hidden(a.t, a.view, C_PROG)); /* widths only */
    free_app(&a);
}

/* -- property grid --------------------------------------------------------------- */

typedef struct prec_t {
    int n;
    gates_node_t source[16];
    gates_u32 id[16];
    char text[16][16];
    bool checked[16];
    gates_i64 value[16];
    gates_event_kind_t kind[16];
} prec_t;

static void prop_record(gates_tree_t *tree, const gates_event_t *ev, void *user) {
    (void)tree;
    prec_t *r = user;
    if (r->n >= 16) return;
    r->source[r->n] = ev->source;
    r->id[r->n] = ev->result;
    size_t n = ev->text.size < 15 ? ev->text.size : 15;
    memcpy(r->text[r->n], ev->text.ptr != nullptr ? (const char *)ev->text.ptr : "", n);
    r->text[r->n][n] = 0;
    r->checked[r->n] = ev->checked;
    r->value[r->n] = ev->value;
    r->kind[r->n] = ev->kind;
    r->n++;
}

static const gates_option_t sizes[] = { { .id = 1, .label = GATES_STR_INIT("Small") },
                                        { .id = 2, .label = GATES_STR_INIT("Large") } };

static void build_props(gates_tree_t *t, gates_node_t pg) {
    GT_ASSERT_OK(gates_propgrid_add_text(t, pg, GATES_STR("General"), 1, GATES_STR("Title"), GATES_STR("Report")));
    GT_ASSERT_OK(gates_propgrid_add_bool(t, pg, GATES_STR("General"), 2, GATES_STR("Visible"), true));
    GT_ASSERT_OK(gates_propgrid_add_choice(t, pg, GATES_STR("Layout"), 3, GATES_STR("Size"), sizes, 2, 1));
    gates_range_t r = { .min = 0, .max = 100, .value = 10 };
    GT_ASSERT_OK(gates_propgrid_add_number(t, pg, GATES_STR("Layout"), 4, GATES_STR("Margin"), &r));
    GT_ASSERT_OK(gates_propgrid_add_text(t, pg, GATES_STR(""), 5, GATES_STR("Name"), GATES_STR("")));
}

static gates_node_t child_at(gates_tree_t *t, gates_node_t n, gates_u32 k) {
    gates_node_t c = gates_node_first_child(t, n);
    while (k-- > 0) c = gates_node_next_sibling(t, c);
    return c;
}

static void test_propgrid(void) {
    gates_tree_t *t = nullptr;
    GT_ASSERT_OK(gates_tree_create(&(gates_tree_desc_t){0}, &t));
    gates_node_t root = gates_tree_root(t), pg;
    GT_ASSERT_OK(gates_layout_set(t, root, GATES_LAYOUT_KIND_COLUMN));
    GT_ASSERT(gates_propgrid_create(t, root, nullptr) == PROVEN_ERR_INVALID_ARG);
    GT_ASSERT_OK(gates_propgrid_create(t, root, &pg));
    build_props(t, pg);
    GT_ASSERT(gates_propgrid_count(t, pg) == 5);
    /* Refusals leave nothing behind: id 0, a repeated id, a bad option list, a bad range. */
    gates_u32 kids = gates_node_child_count(t, pg);
    GT_ASSERT(gates_propgrid_add_text(t, pg, GATES_STR(""), 0, GATES_STR("x"), GATES_STR("")) == PROVEN_ERR_INVALID_ARG);
    GT_ASSERT(gates_propgrid_add_bool(t, pg, GATES_STR("New"), 2, GATES_STR("x"), false) == PROVEN_ERR_INVALID_ARG);
    gates_option_t dup[] = { { .id = 1, .label = GATES_STR_INIT("a") }, { .id = 1, .label = GATES_STR_INIT("b") } };
    GT_ASSERT(gates_propgrid_add_choice(t, pg, GATES_STR("New"), 9, GATES_STR("x"), dup, 2, 0) == PROVEN_ERR_INVALID_ARG);
    gates_range_t bad = { .min = 5, .max = 1 };
    GT_ASSERT(gates_propgrid_add_number(t, pg, GATES_STR("New"), 9, GATES_STR("x"), &bad) == PROVEN_ERR_INVALID_ARG);
    GT_ASSERT(gates_propgrid_add_number(t, pg, GATES_STR("New"), 9, GATES_STR("x"), nullptr) == PROVEN_ERR_INVALID_ARG);
    GT_ASSERT(gates_propgrid_add_bool(t, root, GATES_STR(""), 9, GATES_STR("x"), false) == PROVEN_ERR_INVALID_ARG);
    GT_ASSERT(gates_node_child_count(t, pg) == kids);
    GT_ASSERT(gates_node_eq(gates_propgrid_category(t, pg, GATES_STR("New")), GATES_NODE_NULL));
    GT_ASSERT(gates_propgrid_count(t, pg) == 5);
    GT_ASSERT(gates_node_eq(gates_propgrid_editor(t, pg, 9), GATES_NODE_NULL));
    /* Structure: the uncategorized grid first, then General and Layout in order. */
    GT_ASSERT(kids == 3);
    gates_node_t general = gates_propgrid_category(t, pg, GATES_STR("General"));
    gates_node_t lay = gates_propgrid_category(t, pg, GATES_STR("Layout"));
    GT_ASSERT(gates_node_kind(t, general) == GATES_NODE_GROUP && gates_node_kind(t, lay) == GATES_NODE_GROUP);
    GT_ASSERT(gates_node_eq(child_at(t, pg, 1), general) && gates_node_eq(child_at(t, pg, 2), lay));
    /* A category of the same length is another category. */
    GT_ASSERT_OK(gates_propgrid_add_bool(t, pg, GATES_STR("Details"), 6, GATES_STR("Extra"), false));
    gates_node_t details = gates_propgrid_category(t, pg, GATES_STR("Details"));
    GT_ASSERT(!gates_node_eq(details, general) && gates_node_eq(child_at(t, pg, 3), details));
    GT_ASSERT(gates_node_eq(gates_node_parent(t, gates_node_parent(t, gates_propgrid_editor(t, pg, 6))), details));
    GT_ASSERT(gates_node_kind(t, gates_propgrid_editor(t, pg, 1)) == GATES_NODE_TEXTBOX);
    GT_ASSERT(gates_node_kind(t, gates_propgrid_editor(t, pg, 2)) == GATES_NODE_CHECKBOX);
    GT_ASSERT(gates_node_kind(t, gates_propgrid_editor(t, pg, 3)) == GATES_NODE_CHOICE);
    GT_ASSERT(gates_node_kind(t, gates_propgrid_editor(t, pg, 4)) == GATES_NODE_SPIN);
    gates_node_t name_ed = gates_propgrid_editor(t, pg, 5);
    GT_ASSERT(gates_node_eq(gates_node_parent(t, name_ed), child_at(t, pg, 0)));
    GT_ASSERT(str_is(gates_textbox_text(t, gates_propgrid_editor(t, pg, 1)), "Report"));
    GT_ASSERT(gates_checkbox_checked(t, gates_propgrid_editor(t, pg, 2)));
    GT_ASSERT(gates_range_value(t, gates_propgrid_editor(t, pg, 4)) == 10);
    /* Each editor is named by its label; the whole grid passes the audit. */
    GT_ASSERT_OK(gates_layout_run(t, (gates_size_t){ 400, 400 }, be));
    gates_access_info_t info;
    GT_ASSERT_OK(gates_access_info(t, gates_propgrid_editor(t, pg, 2), 0, &info));
    GT_ASSERT(str_is(info.name, "Visible"));
    GT_ASSERT_OK(gates_access_info(t, gates_propgrid_editor(t, pg, 4), 0, &info));
    GT_ASSERT(str_is(info.name, "Margin"));
    gates_access_issue_t issues[8];
    GT_ASSERT(gates_access_audit(t, theme, issues, 8) == 0);
    /* A person's changes reach the grid's handler by property id; program changes are silent. */
    prec_t rec = {0};
    GT_ASSERT(gates_propgrid_set_handler(t, root, prop_record, &rec) == PROVEN_ERR_INVALID_ARG);
    GT_ASSERT_OK(gates_propgrid_set_handler(t, pg, prop_record, &rec));
    GT_ASSERT_OK(gates_textbox_set_text(t, gates_propgrid_editor(t, pg, 1), GATES_STR("Quiet")));
    (void)gates_tree_dispatch_events(t, 0);
    GT_ASSERT(rec.n == 0);
    gates_tree_set_focus(t, gates_propgrid_editor(t, pg, 1));
    type(t, "!");
    gates_tree_set_focus(t, gates_propgrid_editor(t, pg, 2));
    GT_ASSERT(key(t, GATES_KEY_SPACE));
    GT_ASSERT_OK(gates_access_select(t, gates_propgrid_editor(t, pg, 3), 2));
    gates_tree_set_focus(t, gates_node_first_child(t, gates_propgrid_editor(t, pg, 4))); /* the spin box's text */
    GT_ASSERT(key(t, GATES_KEY_UP));
    (void)gates_tree_dispatch_events(t, 0);
    GT_ASSERT(rec.n == 4);
    for (int i = 0; i < rec.n; i++) {
        GT_ASSERT(gates_node_eq(rec.source[i], pg) && rec.kind[i] == GATES_EVENT_VALUE_CHANGED);
    }
    GT_ASSERT(rec.id[0] == 1 && strcmp(rec.text[0], "Quiet!") == 0);
    GT_ASSERT(rec.id[1] == 2 && !rec.checked[1]);
    GT_ASSERT(rec.id[2] == 3 && rec.value[2] == 2);
    GT_ASSERT(rec.id[3] == 4 && rec.value[3] == 11);
    /* A composition is not a change. */
    gates_tree_set_focus(t, gates_propgrid_editor(t, pg, 1));
    (void)gates_input_preedit(t, GATES_STR("ka"), 2);
    (void)gates_input_preedit_cancel(t);
    (void)gates_tree_dispatch_events(t, 0);
    GT_ASSERT(rec.n == 4);
    /* The editors take the spare width. */
    gates_rect_t gr = gates_node_layout_rect(t, child_at(t, pg, 0));
    gates_rect_t nr = gates_node_layout_rect(t, name_ed);
    GT_ASSERT(nr.x + nr.w == gr.x + gr.w);
    /* Folding a category hides its editors from the keyboard; its title is a Tab stop. */
    GT_ASSERT_OK(gates_group_set_expanded(t, lay, false));
    GT_ASSERT(!gates_node_eq(gates_tree_focus(t), gates_propgrid_editor(t, pg, 4)));
    /* Removing the handler: changes are heard no more. */
    GT_ASSERT_OK(gates_propgrid_set_handler(t, pg, nullptr, &rec));
    gates_tree_set_focus(t, gates_propgrid_editor(t, pg, 1));
    type(t, "?");
    (void)gates_tree_dispatch_events(t, 0);
    GT_ASSERT(rec.n == 4);
    gates_tree_destroy(t);
}

static void test_propgrid_failures(void) {
    bool done = false;
    for (int k = 0; k < 400 && !done; k++) {
        fail_alloc_t f = { .inner = proven_heap_allocator(), .left = -1 };
        gates_allocator_t al = { .ctx = &f, .alloc_fn = fa_alloc, .realloc_fn = fa_realloc, .free_fn = fa_free };
        gates_tree_t *t = nullptr;
        GT_ASSERT_OK(gates_tree_create(&(gates_tree_desc_t){ .allocator = al }, &t));
        gates_node_t pg = GATES_NODE_NULL;
        f.left = k;
        gates_err_t err = gates_propgrid_create(t, gates_tree_root(t), &pg);
        gates_range_t r = { .min = 0, .max = 9 };
        gates_u32 added = 0;
        if (gates_is_ok(err)) {
            gates_err_t e[5] = {
                gates_propgrid_add_text(t, pg, GATES_STR("A"), 1, GATES_STR("t"), GATES_STR("v")),
                gates_propgrid_add_bool(t, pg, GATES_STR("A"), 2, GATES_STR("b"), true),
                gates_propgrid_add_choice(t, pg, GATES_STR("B"), 3, GATES_STR("c"), sizes, 2, 1),
                gates_propgrid_add_number(t, pg, GATES_STR(""), 4, GATES_STR("n"), &r),
                gates_propgrid_add_text(t, pg, GATES_STR("C"), 5, GATES_STR("t2"), GATES_STR("")),
            };
            for (int i = 0; i < 5; i++) {
                GT_ASSERT(gates_is_ok(e[i]) || e[i] == PROVEN_ERR_NOMEM);
                if (gates_is_ok(e[i])) {
                    added++;
                    GT_ASSERT(!gates_node_eq(gates_propgrid_editor(t, pg, (gates_prop_id_t)(i + 1)), GATES_NODE_NULL));
                } else {
                    GT_ASSERT(gates_node_eq(gates_propgrid_editor(t, pg, (gates_prop_id_t)(i + 1)), GATES_NODE_NULL));
                }
            }
            GT_ASSERT(gates_propgrid_count(t, pg) == added);
            /* No stray label or empty category: every grid holds label/editor pairs. */
            for (gates_node_t c = gates_node_first_child(t, pg); !gates_node_eq(c, GATES_NODE_NULL);
                 c = gates_node_next_sibling(t, c)) {
                gates_node_t content = gates_node_kind(t, c) == GATES_NODE_GROUP ? child_at(t, c, 1) : c;
                gates_u32 n = gates_node_child_count(t, content);
                GT_ASSERT(n % 2 == 0);
                if (gates_node_kind(t, c) == GATES_NODE_GROUP) GT_ASSERT(n > 0);
            }
            done = added == 5;
        } else {
            GT_ASSERT(err == PROVEN_ERR_NOMEM && gates_node_child_count(t, gates_tree_root(t)) == 0);
        }
        f.left = -1;
        GT_ASSERT_OK(gates_tree_flush_destroys(t));
        gates_tree_destroy(t); /* ASan: nothing leaked at any failure point */
    }
    GT_ASSERT(done);
}

/* Constructors that fail for memory leave nothing in the tree (a label once
 * stayed attached when its own rollback could not allocate). */
static void test_constructor_rollback(void) {
    for (int kind = 0; kind < 4; kind++) {
        bool made = false;
        for (int k = 0; k < 32 && !made; k++) {
            fail_alloc_t f = { .inner = proven_heap_allocator(), .left = -1 };
            gates_allocator_t al = { .ctx = &f, .alloc_fn = fa_alloc, .realloc_fn = fa_realloc, .free_fn = fa_free };
            gates_tree_t *t = nullptr;
            GT_ASSERT_OK(gates_tree_create(&(gates_tree_desc_t){ .allocator = al }, &t));
            gates_node_t root = gates_tree_root(t), n = GATES_NODE_NULL;
            f.left = k;
            gates_err_t err = kind == 0 ? gates_label_create(t, root, GATES_STR("name"), &n)
                              : kind == 1 ? gates_checkbox_create(t, root, GATES_STR("x"), false, nullptr, nullptr, &n)
                              : kind == 2 ? gates_textbox_create(t, root, GATES_STR("text"), 8, &n)
                                          : gates_button_create(t, root, GATES_STR("go"), nullptr, nullptr, &n);
            f.left = -1;
            made = gates_is_ok(err);
            GT_ASSERT(gates_node_child_count(t, root) == (made ? 1u : 0u));
            gates_tree_destroy(t);
        }
        GT_ASSERT(made);
    }
}

int main(void) {
    be = gates_text_backend_builtin();
    theme = gates_theme_light();
    test_creation();
    test_paint_kinds();
    test_f2_enter_escape();
    test_refusal();
    test_focus_leaving_commits();
    test_cell_navigation();
    test_sort_mark();
    test_double_click();
    test_checks();
    test_keyboard_extras();
    test_multi_select();
    test_drag_select();
    test_view_apply_selection();
    test_cells_access();
    test_scroll_and_model();
    test_create_failures();
    test_hide_and_move();
    test_tree_first_column();
    test_column_menu();
    test_column_state();
    test_propgrid();
    test_propgrid_failures();
    test_constructor_rollback();
    return gt_report("test_data");
}
