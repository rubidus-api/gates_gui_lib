/* gates_gui_lib - the sorter (0.16.0): a rows model in front of the program's model
 * that shows its rows in the order of the program's compare function. The order is a
 * stable merge sort of row indexes; `order` maps a shown row to the program's row and
 * `inv` back. Every change happens whole or (NOMEM) not at all. Platform-free. */
#include <gates/view.h>
#include <gates/event.h>
#include "gates_tree_internal.h"
#include <proven/heap.h>

struct gates_sorter {
    gates_allocator_t alloc;
    gates_rows_model_t base;     /* the program's model */
    gates_rows_model_t model;    /* what the view binds: user = this sorter */
    gates_sort_compare_fn compare;
    void *compare_user;
    gates_selection_t *sel;      /* borrowed, optional: shown rows */
    gates_column_id_t col;       /* 0 = the program's order */
    gates_sort_dir_t dir;
    gates_u64 n;                 /* rows in order/inv (0 when unsorted) */
    gates_u64 *order;            /* shown row -> program row */
    gates_u64 *inv;              /* program row -> shown row */
    gates_u64 count;             /* the program's row count at the last sort or change */
    gates_u64 rev;
};

/* -- the model the view sees ------------------------------------------------------------------- */

static gates_u64 s_revision(void *u) {
    gates_sorter_t *s = u;
    return s->rev + (s->base.revision != nullptr ? s->base.revision(s->base.user) : 0);
}

static gates_u64 s_count(void *u) {
    gates_sorter_t *s = u;
    return s->base.count(s->base.user);
}

/* The order holds while the program's row count is the one it was made for. Rows came or went and
 * the program has not called gates_sorter_base_changed yet (set_cell may do this, and the view reads
 * the model right after): the program's order, so no row past its count is ever asked for. */
static bool in_order(const gates_sorter_t *s) {
    return s->n != 0 && s->base.count(s->base.user) == s->n;
}

static gates_item_id_t s_id_at(void *u, gates_u64 row) {
    gates_sorter_t *s = u;
    return s->base.id_at(s->base.user, row < s->n && in_order(s) ? s->order[row] : row);
}

static bool s_index_of(void *u, gates_item_id_t id, gates_u64 *row) {
    gates_sorter_t *s = u;
    gates_u64 b = 0;
    if (!s->base.index_of(s->base.user, id, &b)) return false;
    *row = b < s->n && in_order(s) ? s->inv[b] : b;
    return true;
}

static gates_err_t s_cell(void *u, gates_item_id_t id, gates_column_id_t column, gates_cell_t *out) {
    gates_sorter_t *s = u;
    return s->base.cell(s->base.user, id, column, out);
}

static gates_err_t s_set_cell(void *u, gates_item_id_t id, gates_column_id_t column, const gates_cell_t *value) {
    gates_sorter_t *s = u;
    return s->base.set_cell(s->base.user, id, column, value);
}

static gates_u64 s_next_selected(void *u, gates_u64 row) {
    gates_sorter_t *s = u;
    return gates_selection_next(s->sel, row);
}

/* -- create ------------------------------------------------------------------------------------ */

gates_err_t gates_sorter_create(const gates_sorter_desc_t *desc, gates_sorter_t **out) {
    if (out == nullptr) return PROVEN_ERR_INVALID_ARG;
    *out = nullptr;
    if (desc == nullptr || desc->base == nullptr || desc->compare == nullptr || desc->base->count == nullptr ||
        desc->base->id_at == nullptr || desc->base->index_of == nullptr || desc->base->cell == nullptr) {
        return PROVEN_ERR_INVALID_ARG;
    }
    gates_allocator_t a = proven_alloc_is_valid(desc->alloc) ? desc->alloc : proven_heap_allocator();
    proven_result_mem_mut_t r = a.alloc_fn(a.ctx, sizeof(gates_sorter_t), alignof(gates_sorter_t));
    if (!proven_is_ok(r.err)) return r.err;
    gates_sorter_t *s = (gates_sorter_t *)r.value.ptr;
    *s = (gates_sorter_t){ .alloc = a, .base = *desc->base, .compare = desc->compare,
                           .compare_user = desc->compare_user, .sel = desc->selection };
    s->model = (gates_rows_model_t){
        .user = s,
        .revision = s_revision,
        .count = s_count,
        .id_at = s_id_at,
        .index_of = s_index_of,
        .cell = s_cell,
        .set_cell = s->base.set_cell != nullptr ? s_set_cell : nullptr,
        .next_selected = s->sel != nullptr ? s_next_selected : nullptr,
    };
    s->count = s->base.count(s->base.user);
    *out = s;
    return GATES_OK;
}

static void free_order(gates_allocator_t a, gates_u64 *order, gates_u64 *inv) {
    if (order != nullptr) a.free_fn(a.ctx, order);
    if (inv != nullptr) a.free_fn(a.ctx, inv);
}

void gates_sorter_destroy(gates_sorter_t *s) {
    if (s == nullptr) return;
    gates_allocator_t a = s->alloc;
    free_order(a, s->order, s->inv);
    a.free_fn(a.ctx, s);
}

const gates_rows_model_t *gates_sorter_model(gates_sorter_t *s) {
    return s != nullptr ? &s->model : nullptr;
}

gates_column_id_t gates_sorter_column(const gates_sorter_t *s, gates_sort_dir_t *dir) {
    if (dir != nullptr) *dir = s != nullptr ? s->dir : GATES_SORT_NONE;
    return s != nullptr ? s->col : 0;
}

/* -- sorting ----------------------------------------------------------------------------------- */

typedef struct sort_ctx_t {
    const gates_sorter_t *s;
    const gates_item_id_t *ids; /* by program row */
    gates_column_id_t col;
    bool down;
} sort_ctx_t;

/* Row a goes after row b (strictly): what keeps a merge stable. */
static bool after(const sort_ctx_t *c, gates_u64 a, gates_u64 b) {
    int r = c->s->compare(c->s->compare_user, c->ids[a], c->ids[b], c->col);
    int sign = (r > 0) - (r < 0);
    return c->down ? sign < 0 : sign > 0;
}

static gates_u64 *alloc_rows(gates_allocator_t a, gates_u64 n) {
    proven_result_mem_mut_t r = a.alloc_fn(a.ctx, (gates_usize_t)n * sizeof(gates_u64), alignof(gates_u64));
    return proven_is_ok(r.err) ? (gates_u64 *)r.value.ptr : nullptr;
}

/* A new order of the program's n rows (n > 0) by column; NOMEM leaves nothing allocated. */
static gates_err_t sort_rows(const gates_sorter_t *s, gates_u64 n, gates_column_id_t col, gates_sort_dir_t dir,
                             gates_u64 **out_order, gates_u64 **out_inv) {
    if (n > (gates_u64)((gates_usize_t)-1 / sizeof(gates_u64))) return PROVEN_ERR_NOMEM;
    gates_allocator_t a = s->alloc;
    gates_u64 *order = alloc_rows(a, n), *tmp = order != nullptr ? alloc_rows(a, n) : nullptr;
    gates_u64 *ids = tmp != nullptr ? alloc_rows(a, n) : nullptr; /* item ids, by program row */
    gates_u64 *inv = ids != nullptr ? alloc_rows(a, n) : nullptr;
    if (inv == nullptr) {
        free_order(a, order, tmp);
        if (ids != nullptr) a.free_fn(a.ctx, ids);
        return PROVEN_ERR_NOMEM;
    }
    for (gates_u64 r = 0; r < n; r++) {
        order[r] = r;
        ids[r] = s->base.id_at(s->base.user, r);
    }
    sort_ctx_t c = { .s = s, .ids = ids, .col = col, .down = dir == GATES_SORT_DESCENDING };
    gates_u64 *src = order, *dst = tmp;
    for (gates_u64 width = 1; width < n; width *= 2) { /* bottom-up merge sort */
        for (gates_u64 lo = 0; lo < n; lo += 2 * width) {
            gates_u64 mid = lo + width < n ? lo + width : n;
            gates_u64 hi = mid + width < n ? mid + width : n;
            gates_u64 i = lo, j = mid, k = lo;
            while (i < mid && j < hi) dst[k++] = after(&c, src[i], src[j]) ? src[j++] : src[i++];
            while (i < mid) dst[k++] = src[i++];
            while (j < hi) dst[k++] = src[j++];
        }
        gates_u64 *t = src;
        src = dst;
        dst = t;
    }
    if (src != order) { /* the result is in tmp: keep that block */
        tmp = order;
        order = src;
    }
    a.free_fn(a.ctx, tmp);
    a.free_fn(a.ctx, ids);
    for (gates_u64 r = 0; r < n; r++) inv[order[r]] = r;
    *out_order = order;
    *out_inv = inv;
    return GATES_OK;
}

/* A selected shown row before the change -> after it. */
typedef struct remap_t {
    const gates_sorter_t *s;        /* the old order */
    const gates_u64 *inv;           /* the new inverse (null: the program's order) */
    gates_u64 n;                    /* rows in the new inverse */
} remap_t;

static gates_u64 remap_row(void *ctx, gates_u64 row) {
    const remap_t *m = ctx;
    gates_u64 b = row < m->s->n ? m->s->order[row] : row;
    return m->inv != nullptr && b < m->n ? m->inv[b] : b;
}

static bool has_column(const gates_tree_t *tree, gates_node_t view, gates_column_id_t col) {
    for (gates_u32 p = 0;; p++) {
        gates_column_id_t c = gates_view_column_at(tree, view, p);
        if (c == 0) return false;
        if (c == col) return true;
    }
}

/* Orders the rows by col/dir (col 0: the program's order); `keep_sel`: carry the store across,
 * else clear it. Commits the order, the mark and the view change only when everything worked. */
static gates_err_t resort(gates_tree_t *tree, gates_node_t view, gates_sorter_t *s, gates_column_id_t col,
                          gates_sort_dir_t dir, bool keep_sel) {
    gates_u64 n = s->base.count(s->base.user);
    gates_u64 *order = nullptr, *inv = nullptr;
    if (col != 0 && n > 0) {
        gates_err_t err = sort_rows(s, n, col, dir, &order, &inv);
        if (!gates_is_ok(err)) return err;
    }
    if (s->sel != nullptr && keep_sel) {
        remap_t m = { .s = s, .inv = inv, .n = inv != nullptr ? n : 0 };
        gates_err_t err = gates_i_selection_remap(s->sel, n, remap_row, &m);
        if (!gates_is_ok(err)) {
            free_order(s->alloc, order, inv);
            return err;
        }
    } else if (s->sel != nullptr) {
        gates_selection_clear(s->sel);
    }
    free_order(s->alloc, s->order, s->inv);
    s->order = order;
    s->inv = inv;
    s->n = order != nullptr ? n : 0;
    s->col = col;
    s->dir = col != 0 ? dir : GATES_SORT_NONE;
    s->count = n;
    s->rev++;
    gates_err_t err = gates_view_set_sort(tree, view, col, s->dir); /* checked by the caller: cannot fail */
    return gates_is_ok(err) ? gates_view_model_changed(tree, view) : err;
}

gates_err_t gates_sorter_sort(gates_tree_t *tree, gates_node_t view, gates_sorter_t *s, gates_column_id_t column,
                              gates_sort_dir_t dir) {
    if (tree == nullptr || s == nullptr || (gates_u32)dir > GATES_SORT_DESCENDING ||
        !gates_i_view_sortable_by(tree, view, s)) {
        return PROVEN_ERR_INVALID_ARG;
    }
    if (column == 0 || dir == GATES_SORT_NONE) {
        column = 0;
        dir = GATES_SORT_NONE;
    } else if (!has_column(tree, view, column)) {
        return PROVEN_ERR_INVALID_ARG;
    }
    return resort(tree, view, s, column, dir, true);
}

gates_err_t gates_view_apply_sort(gates_tree_t *tree, const gates_event_t *ev, gates_sorter_t *s) {
    if (ev == nullptr || ev->kind != GATES_EVENT_SORT_REQUESTED || s == nullptr) return PROVEN_ERR_INVALID_ARG;
    gates_column_id_t col = (gates_column_id_t)ev->result;
    gates_sort_dir_t dir = s->col == col && s->dir == GATES_SORT_ASCENDING ? GATES_SORT_DESCENDING
                                                                          : GATES_SORT_ASCENDING;
    return gates_sorter_sort(tree, ev->source, s, col, dir);
}

gates_err_t gates_sorter_base_changed(gates_tree_t *tree, gates_node_t view, gates_sorter_t *s) {
    if (tree == nullptr || s == nullptr || !gates_i_view_sortable_by(tree, view, s)) return PROVEN_ERR_INVALID_ARG;
    bool same_rows = s->base.count(s->base.user) == s->count; /* else the store cannot follow */
    return resort(tree, view, s, s->col, s->dir, same_rows);
}
