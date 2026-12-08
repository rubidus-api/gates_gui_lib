/* ctl_table - the table view: columns, header sorting, column resizing, typing into cells.
 *
 * Interaction: a table is a list with named columns and a header. Clicking a
 * header cell asks the application to sort (GATES_EVENT_SORT_REQUESTED with
 * ev->result = the column id). Here a sorter (gates_sorter_t, 0.16.0) does it:
 * the files stay in their own order, the sorter shows them by the compare
 * function below, gates_view_apply_sort picks the direction (a new column
 * ascending, the same column flips) and the header shows a triangle. The
 * selection is an item id, so the selected file stays selected wherever
 * sorting moves it. Dragging a header cell's right edge resizes the column,
 * never below its minimum; wide tables scroll sideways (Shift+wheel, the lower
 * scrollbar).
 *
 * Name and Note are editable, and the table has cell navigation: Enter (or
 * F2) edits the selected row's cell, Tab / Shift+Tab move to the next /
 * previous editable cell (on to the next row), Enter / Shift+Enter and the
 * arrows Up / Down to the same column in the next / previous row, Left /
 * Right at the text's ends to the cell beside; each move commits; Escape
 * cancels. An edit does not re-sort; click the header again to.
 *
 * Shows: 20 000 generated "files" with name, size, type and a note; the sort
 * order and the selected file in a status line.
 *
 * Field check: select a file, click "Size": rows sort by size, the triangle
 * points up, the same file is still selected and scrolled into view (the
 * status line names it); click "Size" again: descending, the triangle points
 * down; press Enter and type a note, Tab, Enter, the arrows: the editor moves
 * from cell to cell and each change stays; type Korean in a note with the
 * IME; Narrator on the table reads "Sorted by Size, ascending"; drag the right
 * edge of "Name" wider and narrower (it stops at its minimum); ESC exits. */
#include <gates/app.h>
#include <gates/window.h>
#include <gates/widget.h>
#include <gates/event.h>
#include <gates/view.h>
#include <gates/ui.h>
#include <gates/access.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TRY(x) do { gates_err_t e_ = (x); if (!gates_is_ok(e_)) return e_; } while (0)
#define FILES 20000u

enum { COL_NAME = 1, COL_SIZE, COL_TYPE, COL_NOTE };

typedef struct demo_t {
    gates_app_t *app;
    gates_tree_t *tree;
    gates_node_t table, status;
    gates_sorter_t *sorter;
    char name[FILES][24];        /* file index -> name; file id = index + 1, row = index */
    char note[FILES][32];
    char buf[48];
} demo_t;

static const char *const types[] = { "text", "image", "audio", "archive", "source" };

static gates_u64 file_size(gates_u32 i) { return (gates_u64)((i * 2654435761u) % 5000000u); }
static const char *file_type(gates_u32 i) { return types[(i * 7u) % 5u]; }

/* The program's model: the files in their own order (row = index). */
static gates_u64 m_count(void *u) { (void)u; return FILES; }
static gates_item_id_t m_id_at(void *u, gates_u64 row) {
    (void)u;
    return row < FILES ? (gates_item_id_t)row + 1 : 0;
}
static bool m_index_of(void *u, gates_item_id_t id, gates_u64 *row) {
    (void)u;
    if (id == 0 || id > FILES) return false;
    *row = id - 1;
    return true;
}
static gates_err_t m_cell(void *u, gates_item_id_t id, gates_column_id_t col, gates_cell_t *out) {
    demo_t *d = u;
    gates_u32 i = (gates_u32)(id - 1);
    const char *text = d->buf;
    if (col == COL_NAME) {
        text = d->name[i];
    } else if (col == COL_NOTE) {
        text = d->note[i];
    } else if (col == COL_SIZE) {
        snprintf(d->buf, sizeof d->buf, "%llu", (unsigned long long)file_size(i));
    } else {
        snprintf(d->buf, sizeof d->buf, "%s", file_type(i));
    }
    out->text = (gates_str_t){ .ptr = (const gates_u8 *)text, .size = strlen(text) };
    return GATES_OK;
}
/* A person typed into Name or Note (the text is borrowed for the call). */
static gates_err_t m_set_cell(void *u, gates_item_id_t id, gates_column_id_t col, const gates_cell_t *value) {
    demo_t *d = u;
    gates_u32 i = (gates_u32)(id - 1);
    char *to = col == COL_NAME ? d->name[i] : col == COL_NOTE ? d->note[i] : nullptr;
    size_t cap = col == COL_NAME ? sizeof d->name[0] : sizeof d->note[0];
    if (to == nullptr || value->text.size >= cap) return PROVEN_ERR_OUT_OF_BOUNDS; /* refused: stays open */
    if (col == COL_NAME && value->text.size == 0) return PROVEN_ERR_INVALID_ARG;   /* a name is needed */
    memcpy(to, value->text.ptr, value->text.size);
    to[value->text.size] = 0;
    return GATES_OK;
}

/* The sorter's compare: ascending order of two files by a column. */
static int compare(void *user, gates_item_id_t a, gates_item_id_t b, gates_column_id_t col) {
    demo_t *d = user;
    gates_u32 x = (gates_u32)(a - 1), y = (gates_u32)(b - 1);
    if (col == COL_SIZE) return file_size(x) < file_size(y) ? -1 : file_size(x) > file_size(y) ? 1 : 0;
    if (col == COL_TYPE) return (int)((x * 7u) % 5u) - (int)((y * 7u) % 5u);
    if (col == COL_NOTE) return strcmp(d->note[x], d->note[y]);
    return strcmp(d->name[x], d->name[y]);
}

static void on_key(gates_window_t *win, const gates_key_event_t *ev, void *user) {
    (void)win;
    demo_t *d = user;
    if (ev->down && ev->key == GATES_KEY_ESCAPE) {
        gates_app_quit(d->app);
    }
}

static void update(demo_t *d) {
    static const char *const names[] = { "file order", "name", "size", "type", "note" };
    char buf[160];
    gates_sort_dir_t dir = GATES_SORT_NONE;
    gates_column_id_t col = gates_sorter_column(d->sorter, &dir);
    gates_item_id_t sel = gates_view_selected(d->tree, d->table);
    int n = snprintf(buf, sizeof buf, "sorted by %s%s   selected: %s", names[col],
                     dir == GATES_SORT_DESCENDING ? " (descending)" : "",
                     sel != 0 ? d->name[sel - 1] : "nothing");
    if (n > 0) {
        (void)gates_widget_set_text(d->tree, d->status,
                                    (gates_str_t){ .ptr = (const gates_u8 *)buf,
                                                   .size = (gates_usize_t)n });
    }
}

static void on_table(gates_tree_t *tree, const gates_event_t *ev, void *user) {
    demo_t *d = user;
    if (ev->kind == GATES_EVENT_SORT_REQUESTED) {
        /* The sorter sorts and sets the mark; the view keeps the selection by id. */
        if (!gates_is_ok(gates_view_apply_sort(tree, ev, d->sorter))) {
            fprintf(stderr, "ctl_table: sorting failed (out of memory); the old order stays\n");
        }
        gates_item_id_t sel = gates_view_selected(tree, d->table);
        if (sel != 0) {
            (void)gates_view_scroll_to(tree, d->table, sel);
        }
    }
    update(d);
}

static gates_err_t build_ui(demo_t *d) {
    gates_tree_t *t = d->tree;
    gates_node_t root = gates_tree_root(t);
    TRY(gates_layout_set(t, root, GATES_LAYOUT_KIND_COLUMN));
    TRY(gates_layout_set_padding(t, root, 12));
    TRY(gates_layout_set_gap(t, root, 8));
    gates_node_t n = GATES_NODE_NULL;
    TRY(gates_label_create(t, root, GATES_STR("Click a header to sort; Enter edits a name or note, Tab moves on"), &n));
    static const gates_column_desc_t cols[] = {
        { .id = COL_NAME, .label = GATES_STR_INIT("Name"), .width = 150, .min_width = 60, .editable = true },
        { .id = COL_SIZE, .label = GATES_STR_INIT("Size"), .width = 80, .min_width = 50 },
        { .id = COL_TYPE, .label = GATES_STR_INIT("Type"), .width = 70, .min_width = 40 },
        { .id = COL_NOTE, .label = GATES_STR_INIT("Note"), .width = 140, .min_width = 50, .editable = true },
    };
    gates_view_desc_t vd = { .columns = cols, .column_count = 4, .header = true, .cell_navigation = true };
    TRY(gates_view_create(t, root, &vd, &d->table));
    TRY(gates_node_set_access_name(t, d->table, GATES_STR("Files")));
    TRY(gates_layout_set_child_grow(t, d->table, 1));
    for (gates_u32 i = 0; i < FILES; i++) {
        snprintf(d->name[i], sizeof d->name[0], "file-%05u.dat", (unsigned)((i * 7919u) % FILES)); /* shuffled */
    }
    gates_rows_model_t model = { .user = d, .count = m_count, .id_at = m_id_at,
                                 .index_of = m_index_of, .cell = m_cell, .set_cell = m_set_cell };
    TRY(gates_sorter_create(&(gates_sorter_desc_t){ .base = &model, .compare = compare, .compare_user = d },
                            &d->sorter));
    TRY(gates_view_set_model(t, d->table, gates_sorter_model(d->sorter)));
    TRY(gates_widget_set_handler(t, d->table, on_table, d));
    TRY(gates_label_create(t, root, GATES_STR(""), &d->status));
    TRY(gates_label_create(t, root, GATES_STR("ESC exits"), &n));
    update(d);
    gates_tree_set_focus(t, d->table);
    return GATES_OK;
}

int main(void) {
    gates_app_t *app = nullptr;
    if (!gates_is_ok(gates_app_create(&(gates_app_desc_t){0}, &app))) {
        return 1;
    }
    demo_t *d = calloc(1, sizeof *d);
    if (d == nullptr) {
        gates_app_destroy(app);
        return 1;
    }
    d->app = app;
    gates_window_callbacks_t cb = { .on_key = on_key, .user_data = d };
    gates_window_desc_t desc = { .title = GATES_STR("gates: table"), .size = { 520, 420 } };
    gates_window_t *win = nullptr;
    if (!gates_is_ok(gates_window_create(app, &desc, &cb, &win))) {
        free(d);
        gates_app_destroy(app);
        return 1;
    }
    d->tree = gates_window_tree(win);
    gates_err_t err = build_ui(d);
    if (!gates_is_ok(err)) {
        fprintf(stderr, "ctl_table: building the window failed (%d)\n", (int)err);
    } else {
        gates_window_request_repaint(win);
        err = gates_app_run(app);
    }
    gates_window_destroy(win);
    gates_sorter_destroy(d->sorter);
    gates_app_destroy(app);
    free(d);
    return gates_is_ok(err) ? 0 : 1;
}
