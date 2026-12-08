/* gates_gui_lib - the sorter (0.16.0, T076): a rows model in the program's order, sorted
 * by the program's compare function; the sort mark, the selected item and a selection
 * store follow a sort. */
#include <gates/gates.h>
#include "gates_test.h"
#include <proven/heap.h>
#include <stdio.h>
#include <string.h>

enum { VW = 400, VH = 300 };
enum { C_NAME = 1, C_SIZE };

static const gates_text_backend_t *be;

/* -- the program's model: rows in insertion order, ids 10, 11, ... ------------------------------ */

typedef struct model_t {
    gates_item_id_t ids[64];
    char name[64][16];
    gates_i32 size[64];
    gates_u64 n;
    int compares;
    int sets;
    bool remove_on_set;          /* set_cell also drops the first row (the model may change there) */
    int bad_rows;                /* id_at asked for a row past the count */
} model_t;

static gates_u64 m_count(void *u) { return ((model_t *)u)->n; }
static gates_item_id_t m_id_at(void *u, gates_u64 row) {
    model_t *m = u;
    if (row >= m->n) m->bad_rows++;
    return row < m->n ? m->ids[row] : 0;
}
static bool m_index_of(void *u, gates_item_id_t id, gates_u64 *row) {
    model_t *m = u;
    for (gates_u64 i = 0; i < m->n; i++) {
        if (m->ids[i] == id) { *row = i; return true; }
    }
    return false;
}
static gates_i64 slot(model_t *m, gates_item_id_t id) {
    gates_u64 r = 0;
    return m_index_of(m, id, &r) ? (gates_i64)r : -1;
}
static gates_err_t m_cell(void *u, gates_item_id_t id, gates_column_id_t col, gates_cell_t *out) {
    model_t *m = u;
    gates_i64 r = slot(m, id);
    if (r < 0) return PROVEN_ERR_INVALID_ARG;
    out->text = col == C_NAME ? (gates_str_t){ (const gates_u8 *)m->name[r], strlen(m->name[r]) } : GATES_STR("n");
    return GATES_OK;
}
static gates_err_t m_set_cell(void *u, gates_item_id_t id, gates_column_id_t col, const gates_cell_t *v) {
    model_t *m = u;
    gates_i64 r = slot(m, id);
    if (r < 0 || col != C_NAME || v->text.size >= sizeof m->name[0]) return PROVEN_ERR_INVALID_ARG;
    memcpy(m->name[r], v->text.ptr, v->text.size);
    m->name[r][v->text.size] = 0;
    m->sets++;
    if (m->remove_on_set) {
        memmove(&m->ids[0], &m->ids[1], (m->n - 1) * sizeof m->ids[0]);
        memmove(&m->name[0], &m->name[1], (m->n - 1) * sizeof m->name[0]);
        memmove(&m->size[0], &m->size[1], (m->n - 1) * sizeof m->size[0]);
        m->n--;
    }
    return GATES_OK;
}
static int compare(void *user, gates_item_id_t a, gates_item_id_t b, gates_column_id_t col) {
    model_t *m = user;
    m->compares++;
    gates_i64 ra = slot(m, a), rb = slot(m, b);
    if (col == C_NAME) return strcmp(m->name[ra], m->name[rb]);
    return (m->size[ra] > m->size[rb]) - (m->size[ra] < m->size[rb]);
}

static void add(model_t *m, const char *name, gates_i32 size) {
    m->ids[m->n] = 10 + m->n;
    snprintf(m->name[m->n], sizeof m->name[0], "%s", name);
    m->size[m->n] = size;
    m->n++;
}

static void fill(model_t *m) {
    memset(m, 0, sizeof *m);
    add(m, "delta", 2);   /* 10 */
    add(m, "alpha", 1);   /* 11 */
    add(m, "charlie", 2); /* 12 */
    add(m, "bravo", 1);   /* 13 */
    add(m, "echo", 2);    /* 14 */
}

/* The shown order as ids through a rows model. */
static bool order_is(const gates_rows_model_t *rm, const gates_item_id_t *want, gates_u64 n) {
    if (rm->count(rm->user) != n) return false;
    for (gates_u64 r = 0; r < n; r++) {
        gates_u64 back = 0;
        if (rm->id_at(rm->user, r) != want[r] || !rm->index_of(rm->user, want[r], &back) || back != r) return false;
    }
    return rm->id_at(rm->user, n) == 0;
}

typedef struct rec_t {
    int sort_requests;
    gates_column_id_t last;
} rec_t;

typedef struct app_t {
    gates_tree_t *t;
    gates_node_t view;
    model_t m;
    gates_rows_model_t base;
    gates_sorter_t *s;
    gates_selection_t *sel;
    rec_t rec;
} app_t;

static void on_view(gates_tree_t *tree, const gates_event_t *ev, void *user) {
    app_t *a = user;
    if (ev->kind == GATES_EVENT_SORT_REQUESTED) {
        a->rec.sort_requests++;
        a->rec.last = (gates_column_id_t)ev->result;
        GT_ASSERT_OK(gates_view_apply_sort(tree, ev, a->s));
    } else if (ev->kind == GATES_EVENT_SELECT_REQUESTED && a->sel != nullptr) {
        GT_ASSERT_OK(gates_view_apply_selection(tree, ev, a->sel));
    }
}

static gates_column_desc_t cols[] = {
    { .id = C_NAME, .label = GATES_STR_INIT("Name"), .width = 120, .editable = true },
    { .id = C_SIZE, .label = GATES_STR_INIT("Size"), .width = 80 },
};

static void make(app_t *a, bool multi, gates_allocator_t alloc) {
    memset(a, 0, sizeof *a);
    fill(&a->m);
    a->base = (gates_rows_model_t){ .user = &a->m, .count = m_count, .id_at = m_id_at, .index_of = m_index_of,
                                    .cell = m_cell, .set_cell = m_set_cell };
    if (multi) GT_ASSERT_OK(gates_selection_create(alloc, &a->sel)); /* the remap allocates from it */
    gates_sorter_desc_t d = { .base = &a->base, .compare = compare, .compare_user = &a->m, .alloc = alloc,
                              .selection = a->sel };
    GT_ASSERT_OK(gates_sorter_create(&d, &a->s));
    GT_ASSERT_OK(gates_tree_create(&(gates_tree_desc_t){0}, &a->t));
    gates_node_t root = gates_tree_root(a->t);
    GT_ASSERT_OK(gates_layout_set(a->t, root, GATES_LAYOUT_KIND_COLUMN));
    gates_view_desc_t vd = { .columns = cols, .column_count = 2, .header = true, .multi_select = multi };
    GT_ASSERT_OK(gates_view_create(a->t, root, &vd, &a->view));
    GT_ASSERT_OK(gates_layout_set_child_grow(a->t, a->view, 1));
    GT_ASSERT_OK(gates_widget_set_handler(a->t, a->view, on_view, a));
    GT_ASSERT_OK(gates_view_set_model(a->t, a->view, gates_sorter_model(a->s)));
    GT_ASSERT_OK(gates_layout_run(a->t, (gates_size_t){ VW, VH }, be));
}

static void destroy(app_t *a) {
    gates_tree_destroy(a->t);
    gates_sorter_destroy(a->s);
    gates_selection_destroy(a->sel);
}

static void click_header(app_t *a, gates_u32 position) {
    gates_rect_t h = gates_view_part_rect(a->t, a->view, GATES_VIEW_PART_HEADER, position);
    gates_pointer_event_t e = { .action = GATES_POINTER_DOWN, .button = GATES_BUTTON_LEFT,
                                .pos = { h.x + 10, h.y + h.h / 2 }, .clicks = 1 };
    (void)gates_input_pointer(a->t, &e);
    e.action = GATES_POINTER_UP;
    (void)gates_input_pointer(a->t, &e);
    (void)gates_tree_dispatch_events(a->t, 0);
}

/* -- tests ------------------------------------------------------------------------------- */

static void test_create(void) {
    model_t m;
    fill(&m);
    gates_rows_model_t base = { .user = &m, .count = m_count, .id_at = m_id_at, .index_of = m_index_of, .cell = m_cell };
    gates_sorter_t *s = (gates_sorter_t *)1;
    GT_ASSERT(gates_sorter_create(nullptr, &s) == PROVEN_ERR_INVALID_ARG && s == nullptr);
    GT_ASSERT(gates_sorter_create(&(gates_sorter_desc_t){ .base = &base }, &s) == PROVEN_ERR_INVALID_ARG); /* no compare */
    GT_ASSERT(gates_sorter_create(&(gates_sorter_desc_t){ .compare = compare }, &s) == PROVEN_ERR_INVALID_ARG);
    gates_rows_model_t half = base;
    half.index_of = nullptr;
    GT_ASSERT(gates_sorter_create(&(gates_sorter_desc_t){ .base = &half, .compare = compare }, &s) ==
              PROVEN_ERR_INVALID_ARG);
    GT_ASSERT_OK(gates_sorter_create(&(gates_sorter_desc_t){ .base = &base, .compare = compare, .compare_user = &m }, &s));
    /* Unsorted: the base order; read-only base: no set_cell; no store: no next_selected. */
    const gates_rows_model_t *rm = gates_sorter_model(s);
    GT_ASSERT(order_is(rm, (gates_item_id_t[]){ 10, 11, 12, 13, 14 }, 5));
    GT_ASSERT(rm->set_cell == nullptr && rm->next_selected == nullptr && rm->row_info == nullptr);
    gates_sort_dir_t dir = GATES_SORT_ASCENDING;
    GT_ASSERT(gates_sorter_column(s, &dir) == 0 && dir == GATES_SORT_NONE);
    gates_sorter_destroy(s);
    gates_sorter_destroy(nullptr);
}

static void test_sort_and_toggle(void) {
    app_t a;
    make(&a, false, (gates_allocator_t){0});
    const gates_rows_model_t *rm = gates_sorter_model(a.s);
    GT_ASSERT_OK(gates_view_set_selected(a.t, a.view, 12)); /* charlie */
    /* A header click: ascending by that column, the mark set, the selected item kept. */
    click_header(&a, 0);
    GT_ASSERT(a.rec.sort_requests == 1 && a.rec.last == C_NAME);
    GT_ASSERT(order_is(rm, (gates_item_id_t[]){ 11, 13, 12, 10, 14 }, 5));
    gates_sort_dir_t dir = GATES_SORT_NONE;
    GT_ASSERT(gates_view_sort(a.t, a.view, &dir) == C_NAME && dir == GATES_SORT_ASCENDING);
    GT_ASSERT(gates_sorter_column(a.s, &dir) == C_NAME && dir == GATES_SORT_ASCENDING);
    GT_ASSERT(gates_view_selected(a.t, a.view) == 12);
    /* The same column again: descending; again: ascending (no unsorted step). */
    click_header(&a, 0);
    GT_ASSERT(order_is(rm, (gates_item_id_t[]){ 14, 10, 12, 13, 11 }, 5));
    GT_ASSERT(gates_view_sort(a.t, a.view, &dir) == C_NAME && dir == GATES_SORT_DESCENDING);
    click_header(&a, 0);
    GT_ASSERT(order_is(rm, (gates_item_id_t[]){ 11, 13, 12, 10, 14 }, 5));
    /* Another column starts ascending; equal rows keep the base order (stable), both ways. */
    click_header(&a, 1);
    GT_ASSERT(order_is(rm, (gates_item_id_t[]){ 11, 13, 10, 12, 14 }, 5));
    click_header(&a, 1);
    GT_ASSERT(order_is(rm, (gates_item_id_t[]){ 10, 12, 14, 11, 13 }, 5));
    GT_ASSERT(gates_view_selected(a.t, a.view) == 12);
    /* Cells and edits go to the base by id; an edit does not re-sort. */
    gates_cell_t c = {0};
    GT_ASSERT_OK(rm->cell(rm->user, 13, C_NAME, &c));
    GT_ASSERT(c.text.size == 5 && memcmp(c.text.ptr, "bravo", 5) == 0);
    GT_ASSERT_OK(gates_view_edit(a.t, a.view, 10, C_NAME));
    (void)gates_input_char(a.t, 'z');
    gates_key_event_t enter = { .key = GATES_KEY_ENTER, .down = true };
    (void)gates_input_key(a.t, &enter);
    GT_ASSERT(a.m.sets == 1 && strcmp(a.m.name[0], "z") == 0);
    GT_ASSERT(order_is(rm, (gates_item_id_t[]){ 10, 12, 14, 11, 13 }, 5));
    /* The program sorts directly; column 0 goes back to the base order and clears the mark. */
    GT_ASSERT_OK(gates_sorter_sort(a.t, a.view, a.s, C_NAME, GATES_SORT_ASCENDING));
    GT_ASSERT(order_is(rm, (gates_item_id_t[]){ 11, 13, 12, 14, 10 }, 5));
    GT_ASSERT_OK(gates_sorter_sort(a.t, a.view, a.s, 0, GATES_SORT_NONE));
    GT_ASSERT(order_is(rm, (gates_item_id_t[]){ 10, 11, 12, 13, 14 }, 5));
    GT_ASSERT(gates_view_sort(a.t, a.view, nullptr) == 0);
    /* Bad requests. */
    GT_ASSERT(gates_sorter_sort(a.t, a.view, a.s, 99, GATES_SORT_ASCENDING) == PROVEN_ERR_INVALID_ARG);
    GT_ASSERT(gates_sorter_sort(a.t, a.view, a.s, C_NAME, (gates_sort_dir_t)9) == PROVEN_ERR_INVALID_ARG);
    gates_event_t other = { .kind = GATES_EVENT_ACTIVATED, .source = a.view };
    GT_ASSERT(gates_view_apply_sort(a.t, &other, a.s) == PROVEN_ERR_INVALID_ARG);
    destroy(&a);
}

static void test_base_changed(void) {
    app_t a;
    make(&a, false, (gates_allocator_t){0});
    const gates_rows_model_t *rm = gates_sorter_model(a.s);
    GT_ASSERT_OK(gates_sorter_sort(a.t, a.view, a.s, C_NAME, GATES_SORT_ASCENDING));
    /* Rows added at the base's end and one removed: re-sorted in place. */
    add(&a.m, "aardvark", 3); /* 15 */
    add(&a.m, "zulu", 3);     /* 16 */
    GT_ASSERT_OK(gates_sorter_base_changed(a.t, a.view, a.s));
    GT_ASSERT(order_is(rm, (gates_item_id_t[]){ 15, 11, 13, 12, 10, 14, 16 }, 7));
    memmove(&a.m.ids[1], &a.m.ids[2], 5 * sizeof a.m.ids[0]); /* alpha (11) goes */
    memmove(&a.m.name[1], &a.m.name[2], 5 * sizeof a.m.name[0]);
    memmove(&a.m.size[1], &a.m.size[2], 5 * sizeof a.m.size[0]);
    a.m.n--;
    GT_ASSERT_OK(gates_sorter_base_changed(a.t, a.view, a.s));
    GT_ASSERT(order_is(rm, (gates_item_id_t[]){ 15, 13, 12, 10, 14, 16 }, 6));
    GT_ASSERT(gates_view_sort(a.t, a.view, nullptr) == C_NAME);
    /* Unsorted, it only tells the view. */
    GT_ASSERT_OK(gates_sorter_sort(a.t, a.view, a.s, 0, GATES_SORT_NONE));
    a.m.n--;
    GT_ASSERT_OK(gates_sorter_base_changed(a.t, a.view, a.s));
    GT_ASSERT(order_is(rm, (gates_item_id_t[]){ 10, 12, 13, 14, 15 }, 5));
    destroy(&a);
}

/* The program's rows changed and it has not said so yet: the sorter answers in the program's order
 * (never a row past its count) until gates_sorter_base_changed. Here set_cell, the one callback that
 * may change the model, removes a row while the view reads the model back. */
static void test_stale_order(void) {
    app_t a;
    make(&a, false, (gates_allocator_t){0});
    const gates_rows_model_t *rm = gates_sorter_model(a.s);
    GT_ASSERT_OK(gates_sorter_sort(a.t, a.view, a.s, C_NAME, GATES_SORT_DESCENDING)); /* 14 10 12 13 11 */
    a.m.n -= 2; /* 13 and 14 go */
    a.m.bad_rows = 0;
    for (gates_u64 r = 0; r < rm->count(rm->user); r++) (void)rm->id_at(rm->user, r);
    GT_ASSERT(a.m.bad_rows == 0); /* (order_is below also asks one past the end, on purpose) */
    GT_ASSERT(order_is(rm, (gates_item_id_t[]){ 10, 11, 12 }, 3)); /* the program's order meanwhile */
    GT_ASSERT_OK(gates_sorter_base_changed(a.t, a.view, a.s));
    GT_ASSERT(order_is(rm, (gates_item_id_t[]){ 10, 12, 11 }, 3));
    a.m.n = 5;
    GT_ASSERT_OK(gates_sorter_base_changed(a.t, a.view, a.s));
    /* An edit whose set_cell removes a row: the view reads the model at once. */
    a.m.remove_on_set = true;
    a.m.bad_rows = 0;
    GT_ASSERT_OK(gates_view_edit(a.t, a.view, 12, C_NAME));
    (void)gates_input_char(a.t, 'q');
    gates_key_event_t enter = { .key = GATES_KEY_ENTER, .down = true };
    (void)gates_input_key(a.t, &enter);
    gates_draw_list_t dl;
    GT_ASSERT_OK(gates_draw_list_init(&dl, (gates_allocator_t){0}, 0));
    GT_ASSERT_OK(gates_layout_run(a.t, (gates_size_t){ VW, VH }, be));
    GT_ASSERT_OK(gates_paint_tree(a.t, &dl, gates_theme_light(), be));
    gates_draw_list_deinit(&dl);
    GT_ASSERT(a.m.sets == 1 && a.m.n == 4 && a.m.bad_rows == 0);
    GT_ASSERT(gates_view_selected(a.t, a.view) == 12);
    GT_ASSERT_OK(gates_sorter_base_changed(a.t, a.view, a.s));
    GT_ASSERT(order_is(rm, (gates_item_id_t[]){ 12, 14, 13, 11 }, 4)); /* q, echo, bravo, alpha */
    destroy(&a);
}

static void test_multi_select(void) {
    app_t a;
    make(&a, true, (gates_allocator_t){0});
    const gates_rows_model_t *rm = gates_sorter_model(a.s);
    GT_ASSERT(rm->next_selected != nullptr);
    /* Select delta (10) and charlie (12): rows 0 and 2 of the base order. */
    GT_ASSERT_OK(gates_selection_add(a.sel, 0, 0));
    GT_ASSERT_OK(gates_selection_add(a.sel, 2, 2));
    GT_ASSERT_OK(gates_view_model_changed(a.t, a.view));
    /* Sorted by name (11, 13, 12, 10, 14): they are now rows 2 and 3. */
    GT_ASSERT_OK(gates_sorter_sort(a.t, a.view, a.s, C_NAME, GATES_SORT_ASCENDING));
    GT_ASSERT(gates_selection_count(a.sel) == 2 && gates_selection_range_count(a.sel) == 1);
    GT_ASSERT(gates_selection_contains(a.sel, 2) && gates_selection_contains(a.sel, 3));
    GT_ASSERT(rm->next_selected(rm->user, 0) == 2);
    /* Descending (14, 10, 12, 13, 11): rows 1 and 2. */
    GT_ASSERT_OK(gates_sorter_sort(a.t, a.view, a.s, C_NAME, GATES_SORT_DESCENDING));
    GT_ASSERT(gates_selection_contains(a.sel, 1) && gates_selection_contains(a.sel, 2) &&
              gates_selection_count(a.sel) == 2);
    /* A person's selection after the sort is in shown rows. */
    gates_tree_set_focus(a.t, a.view);
    gates_key_event_t home = { .key = GATES_KEY_HOME, .down = true };
    (void)gates_input_key(a.t, &home);
    (void)gates_tree_dispatch_events(a.t, 0);
    GT_ASSERT(gates_selection_count(a.sel) == 1 && gates_selection_contains(a.sel, 0));
    GT_ASSERT(gates_view_selected(a.t, a.view) == 14);
    /* Back to the base order: row 0 is echo (14) at base row 4. */
    GT_ASSERT_OK(gates_sorter_sort(a.t, a.view, a.s, 0, GATES_SORT_NONE));
    GT_ASSERT(gates_selection_count(a.sel) == 1 && gates_selection_contains(a.sel, 4));
    /* Rows came or went: the store cannot follow, it is cleared (the focus row stays by id). */
    GT_ASSERT_OK(gates_sorter_sort(a.t, a.view, a.s, C_NAME, GATES_SORT_ASCENDING));
    add(&a.m, "foxtrot", 1);
    GT_ASSERT_OK(gates_sorter_base_changed(a.t, a.view, a.s));
    GT_ASSERT(gates_selection_count(a.sel) == 0);
    GT_ASSERT(gates_view_selected(a.t, a.view) == 14);
    destroy(&a);
}

/* -- refused views and NOMEM -------------------------------------------------------------------- */

typedef struct fail_t { int left; } fail_t; /* allocations allowed before failing */
static proven_result_mem_mut_t f_alloc(void *ctx, gates_usize_t size, gates_usize_t align) {
    fail_t *f = ctx;
    if (f->left == 0) return (proven_result_mem_mut_t){ .err = PROVEN_ERR_NOMEM };
    f->left--;
    gates_allocator_t h = proven_heap_allocator();
    return h.alloc_fn(h.ctx, size, align);
}
static void f_free(void *ctx, void *p) {
    (void)ctx;
    gates_allocator_t h = proven_heap_allocator();
    h.free_fn(h.ctx, p);
}
static proven_result_mem_mut_t f_realloc(void *ctx, void *p, proven_size_t os, proven_size_t ns, proven_size_t align) {
    fail_t *f = ctx;
    if (f->left == 0) return (proven_result_mem_mut_t){ .err = PROVEN_ERR_NOMEM };
    f->left--;
    gates_allocator_t h = proven_heap_allocator();
    return h.realloc_fn(h.ctx, p, os, ns, align);
}

static void test_refused_and_nomem(void) {
    app_t a;
    fail_t f = { .left = 1 << 20 };
    make(&a, true, (gates_allocator_t){ .ctx = &f, .alloc_fn = f_alloc, .realloc_fn = f_realloc, .free_fn = f_free });
    const gates_rows_model_t *rm = gates_sorter_model(a.s);
    GT_ASSERT_OK(gates_selection_add(a.sel, 0, 0));
    GT_ASSERT_OK(gates_sorter_sort(a.t, a.view, a.s, C_SIZE, GATES_SORT_ASCENDING));
    gates_item_id_t before[] = { 11, 13, 10, 12, 14 };
    GT_ASSERT(order_is(rm, before, 5) && gates_selection_contains(a.sel, 2));
    /* Every allocation point fails in turn: nothing changes (order, mark, selection). */
    for (int k = 0; k < 8; k++) {
        f.left = k;
        gates_err_t err = gates_sorter_sort(a.t, a.view, a.s, C_NAME, GATES_SORT_ASCENDING);
        if (gates_is_ok(err)) {
            GT_ASSERT(k > 0);
            break;
        }
        GT_ASSERT(err == PROVEN_ERR_NOMEM);
        GT_ASSERT(order_is(rm, before, 5));
        GT_ASSERT(gates_selection_count(a.sel) == 1 && gates_selection_contains(a.sel, 2));
        gates_sort_dir_t dir;
        GT_ASSERT(gates_view_sort(a.t, a.view, &dir) == C_SIZE && dir == GATES_SORT_ASCENDING);
    }
    f.left = 1 << 20;
    GT_ASSERT(order_is(rm, (gates_item_id_t[]){ 11, 13, 12, 10, 14 }, 5));
    /* Another view, a tree view or a log are refused. */
    gates_node_t root = gates_tree_root(a.t), plain, treev, logv;
    GT_ASSERT_OK(gates_view_create(a.t, root, &(gates_view_desc_t){ .columns = cols, .column_count = 2 }, &plain));
    GT_ASSERT(gates_sorter_sort(a.t, plain, a.s, C_NAME, GATES_SORT_ASCENDING) == PROVEN_ERR_INVALID_ARG);
    GT_ASSERT_OK(gates_view_create(a.t, root, &(gates_view_desc_t){ .columns = cols, .column_count = 2, .tree = true },
                                   &treev));
    GT_ASSERT(gates_sorter_sort(a.t, treev, a.s, C_NAME, GATES_SORT_ASCENDING) == PROVEN_ERR_INVALID_ARG);
    GT_ASSERT_OK(gates_log_create(a.t, root, &(gates_log_desc_t){0}, &logv));
    GT_ASSERT(gates_sorter_sort(a.t, logv, a.s, C_NAME, GATES_SORT_ASCENDING) == PROVEN_ERR_INVALID_ARG);
    destroy(&a);
}

int main(void) {
    be = gates_text_backend_builtin();
    test_create();
    test_sort_and_toggle();
    test_base_changed();
    test_stale_order();
    test_multi_select();
    test_refused_and_nomem();
    return gt_report("test_sort");
}
