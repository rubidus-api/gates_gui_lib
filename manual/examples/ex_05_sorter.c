/* manual example (host): a price list sorted by the sorter and typed into with cell navigation.
 * expect: by price: Kiwi Pear Apple Fig; descending: Fig Apple Pear Kiwi; typed: Fig=4 Apple=2 */
#include <gates/gates.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { COL_NAME = 1, COL_PRICE = 2 };

typedef struct fruit_t {
    char name[16];
    char price[8];
} fruit_t;

/* The program's rows, in its own order: id = row + 1. */
static fruit_t fruit[] = { { "Apple", "3" }, { "Pear", "2" }, { "Kiwi", "1" }, { "Fig", "5" } };
enum { N = 4 };

static gates_u64 f_count(void *u) { (void)u; return N; }
static gates_item_id_t f_id_at(void *u, gates_u64 row) { (void)u; return row < N ? row + 1 : 0; }
static bool f_index_of(void *u, gates_item_id_t id, gates_u64 *row) {
    (void)u;
    if (id == 0 || id > N) return false;
    *row = id - 1;
    return true;
}
static gates_err_t f_cell(void *u, gates_item_id_t id, gates_column_id_t col, gates_cell_t *out) {
    (void)u;
    const char *s = col == COL_NAME ? fruit[id - 1].name : fruit[id - 1].price;
    out->text = (gates_str_t){ .ptr = (const gates_u8 *)s, .size = strlen(s) };
    return GATES_OK;
}
static gates_err_t f_set_cell(void *u, gates_item_id_t id, gates_column_id_t col, const gates_cell_t *value) {
    (void)u;
    char *to = col == COL_NAME ? fruit[id - 1].name : fruit[id - 1].price;
    if (value->text.size == 0 || value->text.size >= sizeof fruit[0].price) return PROVEN_ERR_INVALID_ARG;
    memcpy(to, value->text.ptr, value->text.size);
    to[value->text.size] = 0;
    return GATES_OK;
}
/* The sorter asks: does a come before b in ascending order? */
static int by(void *u, gates_item_id_t a, gates_item_id_t b, gates_column_id_t col) {
    (void)u;
    if (col == COL_PRICE) return atoi(fruit[a - 1].price) - atoi(fruit[b - 1].price);
    return strcmp(fruit[a - 1].name, fruit[b - 1].name);
}

static void print_order(const char *what, const gates_rows_model_t *shown) {
    printf("%s:", what);
    for (gates_u64 r = 0; r < shown->count(shown->user); r++) printf(" %s", fruit[shown->id_at(shown->user, r) - 1].name);
}

static void press(gates_tree_t *t, gates_key_t key) {
    gates_key_event_t ev = { .key = key, .down = true };
    (void)gates_input_key(t, &ev);
    ev.down = false;
    (void)gates_input_key(t, &ev);
}

int main(void) {
    gates_tree_t *t = nullptr;
    if (!gates_is_ok(gates_tree_create(&(gates_tree_desc_t){0}, &t))) return 1;
    const gates_column_desc_t cols[] = {
        { .id = COL_NAME, .label = GATES_STR_INIT("Fruit"), .width = 100 },
        { .id = COL_PRICE, .label = GATES_STR_INIT("Price"), .width = 60, .editable = true },
    };
    gates_rows_model_t model = { .count = f_count, .id_at = f_id_at, .index_of = f_index_of,
                                 .cell = f_cell, .set_cell = f_set_cell };
    gates_sorter_t *sorter = nullptr;
    gates_node_t table;
    if (!gates_is_ok(gates_sorter_create(&(gates_sorter_desc_t){ .base = &model, .compare = by }, &sorter)) ||
        !gates_is_ok(gates_view_create(t, gates_tree_root(t),
                                       &(gates_view_desc_t){ .columns = cols, .column_count = 2, .header = true,
                                                             .cell_navigation = true },
                                       &table)) ||
        !gates_is_ok(gates_view_set_model(t, table, gates_sorter_model(sorter))) ||
        !gates_is_ok(gates_layout_run(t, (gates_size_t){ 240, 160 }, gates_text_backend_builtin()))) {
        return 1;
    }
    const gates_rows_model_t *shown = gates_sorter_model(sorter);
    /* What a click on "Price" does when the handler passes SORT_REQUESTED to gates_view_apply_sort:
     * ascending first, the other way on the next click. */
    gates_event_t click = { .kind = GATES_EVENT_SORT_REQUESTED, .source = table, .result = COL_PRICE };
    (void)gates_view_apply_sort(t, &click, sorter);
    print_order("by price", shown);
    (void)gates_view_apply_sort(t, &click, sorter);
    print_order("; descending", shown);

    /* A person selects the first row and types: Enter edits the price, Enter again moves down. */
    gates_tree_set_focus(t, table);
    press(t, GATES_KEY_HOME);
    press(t, GATES_KEY_ENTER);
    (void)gates_input_char(t, '4');
    press(t, GATES_KEY_ENTER);
    (void)gates_input_char(t, '2');
    press(t, GATES_KEY_ENTER);
    printf("; typed: %s=%s %s=%s\n", fruit[3].name, fruit[3].price, fruit[0].name, fruit[0].price);
    gates_tree_destroy(t);
    gates_sorter_destroy(sorter);
    return 0;
}
