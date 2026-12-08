# 5장 - 내 데이터 위의 뷰

헤더: `gates/view.h`.

## 줄이 몇 개든 노드 하나

백만 줄짜리 목록도 노드 하나다. 줄은 응용의 것이다. 응용은 모델로 줄을 설명한다. 몇 줄인지, 한
자리의 id 가 무엇인지, id 의 자리가 어디인지, 칸의 글이 무엇인지를 말한다. gates 는 보이는 줄만
묻는다(한 번에 `GATES_VIEW_MAX_ROWS` 줄까지). gates 로 복사되는 것은 없고, 백만 줄을 스크롤하는
비용은 한 화면을 스크롤하는 비용과 같다.

줄에는 id(`gates_item_id_t`, 0 이 아니고 변하지 않음)가 있다. 고른 것(selection)은 자리가 아니라
id 이므로, 위에 줄이 끼어들거나 다른 곳이 지워지거나 정렬되어도 같은 줄에 머문다. 응용은 줄을
바꾼 뒤 `gates_view_model_changed` 를 부른다. 고른 줄이 없어졌으면 고른 것이 가장 가까운 남은 줄로
옮겨 가고, 출처가 PROGRAM 인 SELECTION_CHANGED 가 이를 알린다.

<!-- example: manual/examples/ex_06_view.c -->
```c
/* manual example (host): a list over the application's own rows.
 * expect: selected 3 (Cherry); after removing it: 4 (Damson), origin program */
#include <gates/gates.h>

#include <stdio.h>
#include <string.h>

typedef struct row_t {
    gates_item_id_t id;          /* stable: survives inserts, removals, sorting */
    const char *name;
} row_t;

typedef struct fruits_t {
    row_t rows[8];
    gates_u64 n;
} fruits_t;

/* The model: gates asks only for the rows it shows, by position and by id. */
static gates_u64 f_count(void *u) { return ((fruits_t *)u)->n; }
static gates_item_id_t f_id_at(void *u, gates_u64 row) { return ((fruits_t *)u)->rows[row].id; }
static bool f_index_of(void *u, gates_item_id_t id, gates_u64 *row) {
    fruits_t *f = u;
    for (gates_u64 i = 0; i < f->n; i++) {
        if (f->rows[i].id == id) { *row = i; return true; }
    }
    return false;
}
static gates_err_t f_cell(void *u, gates_item_id_t id, gates_column_id_t col, gates_cell_t *out) {
    (void)col;
    gates_u64 row;
    if (!f_index_of(u, id, &row)) return PROVEN_ERR_INVALID_ARG;
    const char *s = ((fruits_t *)u)->rows[row].name;
    out->text = (gates_str_t){ .ptr = (const gates_u8 *)s, .size = strlen(s) };
    return GATES_OK;
}

static gates_item_id_t last_id;
static gates_event_origin_t last_origin;

static void on_view(gates_tree_t *tree, const gates_event_t *ev, void *user) {
    (void)tree;
    (void)user;
    if (ev->kind == GATES_EVENT_SELECTION_CHANGED) {
        last_id = ev->item;
        last_origin = ev->origin;
    }
}

static const char *name_of(fruits_t *f, gates_item_id_t id) {
    gates_u64 row;
    return f_index_of(f, id, &row) ? f->rows[row].name : "none";
}

int main(void) {
    fruits_t f = { .rows = { { 1, "Apple" }, { 2, "Banana" }, { 3, "Cherry" }, { 4, "Damson" }, { 5, "Elder" } }, .n = 5 };
    gates_tree_t *t = nullptr;
    if (!gates_is_ok(gates_tree_create(&(gates_tree_desc_t){0}, &t))) return 1;
    gates_node_t list;
    gates_rows_model_t model = { .user = &f, .count = f_count, .id_at = f_id_at, .index_of = f_index_of, .cell = f_cell };
    if (!gates_is_ok(gates_view_create(t, gates_tree_root(t), &(gates_view_desc_t){0}, &list)) ||
        !gates_is_ok(gates_view_set_model(t, list, &model)) ||
        !gates_is_ok(gates_widget_set_handler(t, list, on_view, nullptr)) ||
        !gates_is_ok(gates_layout_run(t, (gates_size_t){ 200, 160 }, gates_text_backend_builtin()))) {
        return 1;
    }
    /* A person picks the third row. */
    if (!gates_is_ok(gates_access_select(t, list, 3))) return 1;
    (void)gates_tree_dispatch_events(t, 0);
    printf("selected %llu (%s); ", (unsigned long long)last_id, name_of(&f, last_id));

    /* The application removes that row, then tells the view its rows changed:
     * the selection moves to the nearest remaining row and says so. */
    memmove(&f.rows[2], &f.rows[3], 2 * sizeof f.rows[0]);
    f.n = 4;
    if (!gates_is_ok(gates_view_model_changed(t, list))) return 1;
    (void)gates_tree_dispatch_events(t, 0);
    printf("after removing it: %llu (%s), origin %s\n", (unsigned long long)last_id, name_of(&f, last_id),
           last_origin == GATES_ORIGIN_PROGRAM ? "program" : "user");
    gates_tree_destroy(t);
    return 0;
}
```

## 목록, 표, 트리, 로그

- 목록에는 열이 없다. 묻는 칸은 열 0 이다.
- 표에는 열(`gates_column_desc_t`: id, 이름, 너비, 최소 너비)이 있고 머리줄을 보일 수 있다. 머리
  칸을 누르면 열 id 와 함께 SORT_REQUESTED 가 온다. 응용이 줄을 정렬하고
  `gates_view_model_changed` 를 부르거나, 정렬기에 맡긴다(아래). 머리 칸의 가장자리를 끌면 열 너비가 바뀐다.
  `gates_view_set_column_hidden` 과 `gates_view_move_column` 으로 열을 고르고 순서를 정한다. 설명에
  `column_menu` 를 주면 머리줄을 오른쪽 단추로 누르거나(표에서는 Shift+F10) 열마다 체크 항목이 있는
  메뉴가 열리고, 마지막으로 보이는 열은 숨길 수 없다. gates/state.h 는 너비, 순서, 숨긴 열을 저장한다.
- 트리는 모델이 `row_info` 까지 답하는 목록이다. 깊이, 열 수 있는지, 열려 있는지, 불러오는 중인지
  오류인지를 답한다. 열기와 닫기는 요청(EXPAND_REQUESTED)이다. 응용이 펼친 줄들을 바꾸고
  `gates_view_model_changed` 를 부른다. gates 는 보이지 않는 줄을 훑지 않는다.
- 로그(`gates_log_create`)는 줄을 스스로 갖는다. 글을 덧붙이고, 줄 수와 바이트 한도를 지키고,
  가장 오래된 줄부터 버리고, 사람이 스크롤해 떠나지 않은 동안 끝을 따라간다. 스크롤해 떠나거나
  돌아오면 GATES_EVENT_FOLLOW_CHANGED 를 보내므로(따라가는 동안 `ev->result` 는 1) 상태 줄은 포인터를
  지켜보지 않고도 그것을 말할 수 있다.

모든 뷰는 입력에도 답한다. 현재 열(테두리가 그려진 열. Ctrl+Left/Right 나 클릭으로 옮긴다)의 칸이, 현재 열이
없으면 첫 보이는 칸이 친 글자로 시작하는 다음 줄이 선택된다(0.10.0. 1초 쉬면 새로 찾고, 같은 글자를 다시 치면
그런 줄을 차례로 돈다). Ctrl+C 는 선택한 줄의 보이는 칸들을 탭으로 나눠
클립보드에 넣는다.

## 사람이 바꿀 수 있는 칸

열은 글 말고도 보여 줄 수 있다(`gates_column_desc_t.kind`). `GATES_CELL_CHECK` 는 `cell.checked` 로
체크 상자를, `GATES_CELL_PROGRESS` 는 `cell.permille`(0~1000)로 막대를, `GATES_CELL_ICON_TEXT` 는 글
앞에 16 x 16 아이콘(`cell.icon`, 13장)을 그린다. `paint` 함수를 준 열은 칸마다 그 칸 안에서 스스로
그린다.

`editable` 로 표시한 열은 사람이 선택한 줄의 칸을 바꿀 수 있게 하고, 모델은 `set_cell` 함수로 받아들일지
정한다. F2 나 두 번 누르기는 칸 위에 모델의 글을 선택한 채로 글 상자를 연다. Enter 는 확정하고, Escape 는
취소하고, 포커스가 떠나면 확정한다. 체크 열은 Space 나 상자를 누르면 바뀐다. F2 와 Space 가 쓰는 열은
표의 현재 열(마지막으로 누른 칸이나 Ctrl+Left·Ctrl+Right 로 옮긴 열, 선택한 줄에 테두리로 보인다)이
맞는 종류의 고칠 수 있는 열이면 그 열이고, 아니면 그런 첫 열이다. `set_cell` 이 오류를 돌려주면
편집기는 열린 채 잘못됨으로 표시된다(포커스가 이미 떠났다면 그 편집은 버린다). 바뀐 뒤 뷰는 모델을 다시
읽고 줄(`ev->item`)과 열(`ev->result`)을 담아 CELL_EDITED 를 보낸다. 프로그램은
`gates_view_edit` 와 `gates_view_end_edit` 로 같은 일을 할 수 있다.

화면 낭독기에는 표 줄의 칸 하나하나가 따로 된 요소로 보인다. 칸의 글자, 그 열의 이름, 체크 칸의 상태, 진행
칸의 백분율이다. 열이 고칠 수 있으면 체크 칸을 바꾸거나 글자 칸의 값을 정할 수 있고, 이것은 `set_cell` 을
거쳐 CELL_EDITED 로 알려지며 사람의 편집과 똑같이 거절될 수 있다(`gates_access_cell_info`, `_toggle`,
`_set_value`). 보기보다 넓은 표는 화면 낭독기에서도 옆으로 스크롤된다.

<!-- example: manual/examples/ex_05_cells.c -->
```c
/* manual example (host): a shopping list edited in place - a text column and a check column.
 * expect: item 2 is now Bread (column 1), done: yes (column 2); refused empty name: editor still open */
#include <gates/gates.h>

#include <stdio.h>
#include <string.h>

enum { COL_NAME = 1, COL_DONE = 2 };

typedef struct item_t {
    gates_item_id_t id;
    char name[32];
    bool done;
} item_t;

typedef struct list_t {
    item_t items[4];
    gates_u64 n;
} list_t;

static gates_u64 l_count(void *u) { return ((list_t *)u)->n; }
static gates_item_id_t l_id_at(void *u, gates_u64 row) { return ((list_t *)u)->items[row].id; }
static bool l_index_of(void *u, gates_item_id_t id, gates_u64 *row) {
    list_t *l = u;
    for (gates_u64 i = 0; i < l->n; i++) {
        if (l->items[i].id == id) { *row = i; return true; }
    }
    return false;
}
static gates_err_t l_cell(void *u, gates_item_id_t id, gates_column_id_t col, gates_cell_t *out) {
    gates_u64 row;
    if (!l_index_of(u, id, &row)) return PROVEN_ERR_INVALID_ARG;
    item_t *it = &((list_t *)u)->items[row];
    if (col == COL_DONE) {
        out->checked = it->done;
    } else {
        out->text = (gates_str_t){ .ptr = (const gates_u8 *)it->name, .size = strlen(it->name) };
    }
    return GATES_OK;
}
/* A person changed a cell: the model decides. An empty name is refused. */
static gates_err_t l_set_cell(void *u, gates_item_id_t id, gates_column_id_t col, const gates_cell_t *value) {
    gates_u64 row;
    if (!l_index_of(u, id, &row)) return PROVEN_ERR_INVALID_ARG;
    item_t *it = &((list_t *)u)->items[row];
    if (col == COL_DONE) {
        it->done = value->checked;
        return GATES_OK;
    }
    if (value->text.size == 0 || value->text.size >= sizeof it->name) return PROVEN_ERR_INVALID_ARG;
    memcpy(it->name, value->text.ptr, value->text.size);
    it->name[value->text.size] = 0;
    return GATES_OK;
}

static list_t list = { .items = { { 1, "Milk", false }, { 2, "Bred", false }, { 3, "Eggs", true } }, .n = 3 };

static void on_view(gates_tree_t *tree, const gates_event_t *ev, void *user) {
    (void)tree;
    (void)user;
    if (ev->kind != GATES_EVENT_CELL_EDITED) return;
    gates_u64 row;
    if (!l_index_of(&list, ev->item, &row)) return;
    if (ev->result == COL_NAME) {
        printf("item %llu is now %s (column %u), ", (unsigned long long)ev->item, list.items[row].name, ev->result);
    } else {
        printf("done: %s (column %u); ", list.items[row].done ? "yes" : "no", ev->result);
    }
}

static void press(gates_tree_t *t, gates_key_t key) {
    gates_key_event_t ev = { .key = key, .down = true };
    (void)gates_input_key(t, &ev);
    ev.down = false;
    (void)gates_input_key(t, &ev);
}

static void type(gates_tree_t *t, const char *s) {
    for (; *s != 0; s++) (void)gates_input_char(t, (gates_u32)(unsigned char)*s);
}

int main(void) {
    gates_tree_t *t = nullptr;
    if (!gates_is_ok(gates_tree_create(&(gates_tree_desc_t){0}, &t))) return 1;
    const gates_column_desc_t cols[] = {
        { .id = COL_NAME, .label = GATES_STR_INIT("Item"), .width = 120, .editable = true },
        { .id = COL_DONE, .label = GATES_STR_INIT("Done"), .width = 60, .kind = GATES_CELL_CHECK, .editable = true },
    };
    gates_rows_model_t model = { .user = &list, .count = l_count, .id_at = l_id_at, .index_of = l_index_of,
                                 .cell = l_cell, .set_cell = l_set_cell };
    gates_node_t table;
    if (!gates_is_ok(gates_view_create(t, gates_tree_root(t),
                                       &(gates_view_desc_t){ .columns = cols, .column_count = 2, .header = true },
                                       &table)) ||
        !gates_is_ok(gates_view_set_model(t, table, &model)) ||
        !gates_is_ok(gates_widget_set_handler(t, table, on_view, nullptr)) ||
        !gates_is_ok(gates_layout_run(t, (gates_size_t){ 240, 160 }, gates_text_backend_builtin()))) {
        return 1;
    }
    /* A person selects the second row, presses F2, retypes the name and presses Enter. */
    gates_tree_set_focus(t, table);
    press(t, GATES_KEY_DOWN);
    press(t, GATES_KEY_DOWN);
    press(t, GATES_KEY_F2);
    type(t, "Bread");
    press(t, GATES_KEY_ENTER);
    /* Space toggles the row's check column. */
    press(t, GATES_KEY_SPACE);
    (void)gates_tree_dispatch_events(t, 0);

    /* An empty name is refused: the editor stays open, marked invalid, until Escape. */
    press(t, GATES_KEY_F2);
    press(t, GATES_KEY_DELETE);
    press(t, GATES_KEY_ENTER);
    printf("refused empty name: editor %s\n", gates_view_editing(t, table, nullptr, nullptr) ? "still open" : "closed");
    press(t, GATES_KEY_ESCAPE);
    gates_tree_destroy(t);
    return 0;
}
```

## 표에 이어서 입력하기, 정렬하기

스프레드시트처럼 사람이 채우는 표는 설명에 `cell_navigation` 을 준다(0.16.0). 선택한 줄에서 Enter 를
누르면 F2 가 고칠 칸을 고치기 시작한다(그런 칸이 없으면 Enter 는 전처럼 줄을 실행한다). 글 칸을 고치는
동안 Tab 과 Shift+Tab 은 확정하고 다음·이전 고칠 수 있는 글 칸을 고친다. 줄 끝을 넘으면 다음·이전 줄로,
마지막 칸을 넘으면 표 밖으로 나간다. Enter 와 Shift+Enter, Down 과 Up 은 다음·이전 줄의 같은 열로
간다. Left 와 Right 는 캐럿이 글의 처음이나 끝에 있을 때 옆 칸으로 간다. 옮길 때마다 먼저 확정하고,
확정이 거절되면 아무것도 옮기지 않는다. 선택한 줄에서 친 글자는 여전히 줄을 찾고(글자 찾기), 체크 열은
건너뛰며, Escape 는 전처럼 취소한다.

머리줄은 줄이 어느 열로 정렬되었는지 보인다. `gates_view_set_sort` 는 그 머리 칸 끝에 작은 삼각형을
그리고(오름차순이면 위를 가리킨다), 화면 낭독기는 이것을 표의 상태("Sorted by Price, ascending")로
듣고, gates/state.h 가 저장한다. 표시일 뿐이다.

정렬기(`gates_sorter_t`)는 프로그램 대신 정렬한다. 프로그램은 줄을 제 순서대로 두고 비교 함수를 준다.
정렬기는 프로그램의 모델 앞에 놓이는 줄 모델이고, 뷰에는 이것을 묶는다. SORT_REQUESTED 를 모두
`gates_view_apply_sort` 에 넘기면, 새 열은 오름차순으로, 같은 열은 방향을 뒤집어 정렬하고 표시를
바꾼다. 정렬은 안정적이고, 선택한 항목과, 다중 선택 뷰라면 설명에 준 선택 저장소를 지킨다. 칸과 고치기는
id 로 프로그램의 모델에 간다. 고쳐도 다시 정렬하지 않는다. 줄이 들어오거나 나가면
`gates_sorter_base_changed` 를 부른다(그때까지 줄은 프로그램의 순서로 보이고, 줄 수가 바뀌었으면 선택
저장소는 비워진다). gates/state.h 는 순서가 아니라 표시만 되살린다. 불러온 뒤에는 `gates_view_sort` 가
돌려준 값으로 `gates_sorter_sort` 를 부른다. 정렬은 모든 줄을 훑는다. UI 스레드에서 약 n log n 번 비교하고
줄마다 16 바이트를 쓰며, 메모리가 모자라면 아무것도 바뀌지 않는다. 트리와 로그는 이렇게 정렬할 수 없다.

<!-- example: manual/examples/ex_05_sorter.c -->
```c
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
```

## 여러 줄을 한꺼번에: 다중 선택

`multi_select` 로 만든 뷰는 여러 줄을 고르게 한다. Shift+클릭과 Shift+화살표는 기준점(anchor)에서 범위를
만들고, Ctrl+클릭과 Ctrl+Space 는 한 줄을 넣거나 빼고, Ctrl+A 는 전부를 고르고, Ctrl+화살표는 선택은 그대로
두고 포커스만 옮긴다. 줄을 누른 채 끌면 지나간 줄이 골라지고(누를 때 Ctrl 을 쥐고 있었으면 더해지고), 줄 목록의
위나 아래를 벗어나면 포인터가 움직일 때마다 한 줄씩 스크롤된다(0.10.0). 선택은 줄과 마찬가지로 프로그램의 것이다. 모델은 `next_selected(row)`(`row` 이후의
첫 선택 줄)에 답하고, 몸짓마다 GATES_EVENT_SELECT_REQUESTED 가 온다(`ev->result` 는 ONE, TOGGLE, RANGE,
ADD_RANGE, ALL 가운데 하나, `ev->item` 은 대상 줄, `ev->anchor` 는 범위가 시작하는 줄). 프로그램은 선택을
바꾸고 `gates_view_model_changed` 를 부른다.

gates 는 그리거나 설명하거나 복사하는 줄만 묻기 때문에, 프로그램은 선택한 줄이 몇 개든 작은 모양으로 둘 수
있다. 범위 몇 개로 두면 백만 줄 "전부" 도 범위 하나다. gates 에는 그런 저장소가 있다(0.10.0).
`gates_selection_create` 가 하나를 만들고, 모델의 `next_selected` 는 `gates_selection_next` 로 답하며,
`gates_view_apply_selection(tree, ev, sel)` 이 요청을 적용하고(id 는 모델을 거쳐 줄 번호가 된다) 다시 그린다.
줄을 넣거나 지우면 `gates_selection_rows_inserted` / `_rows_removed` 가 범위를 함께 옮기고,
`gates_selection_range` 로 범위를 하나씩 훑을 수 있다. 선택을 따로 다루는 프로그램은 제 방식대로 두면 된다.
뷰는 저장소를 읽지 않는다. Ctrl+C 는 선택한 줄을
`GATES_VIEW_COPY_MAX`(10000)개까지 스스로 한 줄씩 복사하고, 그보다 많으면 GATES_EVENT_COPY_REQUESTED 를
보내 복사를 프로그램에 맡긴다. `gates_view_selected` 는 계속 포커스 줄이다. 화면 낭독기에는 여럿을 고르는
목록으로 보인다(`gates_access_set_item_selected` 가 한 줄을 넣거나 빼며, 이것도 요청이다).

<!-- example: manual/examples/ex_05_multi.c -->
```c
/* manual example (host): a million rows, selected together - kept in a selection store.
 * expect: 0..999999 after Shift+End; 1..999999 after Ctrl+Space on row 0; 0..999999 after Ctrl+A; copy asked for 1000000 rows */
#include <gates/gates.h>

#include <stdio.h>

#define ROWS 1000000u

/* The model: row r has id r + 1; the store answers next_selected. */
typedef struct app_t {
    gates_selection_t *sel;
    gates_node_t view;
    int copy_asked;
} app_t;

static gates_u64 m_count(void *u) { (void)u; return ROWS; }
static gates_item_id_t m_id_at(void *u, gates_u64 row) { (void)u; return row < ROWS ? row + 1 : 0; }
static bool m_index_of(void *u, gates_item_id_t id, gates_u64 *row) {
    (void)u;
    if (id == 0 || id > ROWS) return false;
    *row = id - 1;
    return true;
}
static gates_err_t m_cell(void *u, gates_item_id_t id, gates_column_id_t col, gates_cell_t *out) {
    (void)u; (void)id; (void)col;
    out->text = GATES_STR("a row");
    return GATES_OK;
}
static gates_u64 m_next_selected(void *u, gates_u64 row) { return gates_selection_next(((app_t *)u)->sel, row); }

/* A person's gesture is a request: the store applies it, then the view repaints. */
static void on_view(gates_tree_t *t, const gates_event_t *ev, void *user) {
    app_t *a = user;
    if (ev->kind == GATES_EVENT_COPY_REQUESTED) a->copy_asked++;
    if (ev->kind == GATES_EVENT_SELECT_REQUESTED) (void)gates_view_apply_selection(t, ev, a->sel);
}

static void press(gates_tree_t *t, gates_key_t key, bool ctrl, bool shift) {
    gates_key_event_t ev = { .key = key, .ctrl = ctrl, .shift = shift, .down = true };
    (void)gates_input_key(t, &ev);
    (void)gates_tree_dispatch_events(t, 0);
}

static void show(const app_t *a, const char *after, bool last) {
    gates_u64 lo = 0, hi = 0;
    for (gates_u32 i = 0; gates_selection_range(a->sel, i, &lo, &hi); i++) {
        printf("%s%llu..%llu", i > 0 ? "," : "", (unsigned long long)lo, (unsigned long long)hi);
    }
    printf(" after %s%s", after, last ? "" : "; ");
}

static gates_err_t no_clip_get(void *ctx, gates_allocator_t al, gates_u8 **out, gates_usize_t *n) {
    (void)ctx; (void)al;
    *out = nullptr;
    *n = 0;
    return GATES_OK;
}
static gates_err_t no_clip_set(void *ctx, gates_str_t text) { (void)ctx; (void)text; return GATES_OK; }

int main(void) {
    gates_tree_t *t = nullptr;
    static app_t a;
    if (!gates_is_ok(gates_tree_create(&(gates_tree_desc_t){0}, &t)) ||
        !gates_is_ok(gates_selection_create((gates_allocator_t){0}, &a.sel))) {
        return 1;
    }
    gates_rows_model_t model = { .user = &a, .count = m_count, .id_at = m_id_at, .index_of = m_index_of,
                                 .cell = m_cell, .next_selected = m_next_selected };
    if (!gates_is_ok(gates_view_create(t, gates_tree_root(t), &(gates_view_desc_t){ .multi_select = true }, &a.view)) ||
        !gates_is_ok(gates_view_set_model(t, a.view, &model)) ||
        !gates_is_ok(gates_widget_set_handler(t, a.view, on_view, &a)) ||
        !gates_is_ok(gates_layout_run(t, (gates_size_t){ 300, 200 }, gates_text_backend_builtin()))) {
        return 1;
    }
    gates_tree_set_clipboard(t, &(gates_clipboard_t){ .get_text = no_clip_get, .set_text = no_clip_set });
    gates_tree_set_focus(t, a.view);
    press(t, GATES_KEY_DOWN, false, false);  /* row 0 alone */
    press(t, GATES_KEY_END, false, true);    /* Shift+End: 0 to the last row */
    show(&a, "Shift+End", false);
    press(t, GATES_KEY_HOME, true, false);   /* Ctrl+Home: the focus moves, nothing asked */
    press(t, GATES_KEY_SPACE, true, false);  /* Ctrl+Space: row 0 leaves the selection */
    show(&a, "Ctrl+Space on row 0", false);
    press(t, GATES_KEY_A, true, false);      /* Ctrl+A: all, one range */
    show(&a, "Ctrl+A", false);
    press(t, GATES_KEY_C, true, false);      /* more than GATES_VIEW_COPY_MAX rows: the program is asked */
    printf("copy asked for %u rows\n", a.copy_asked == 1 ? ROWS : 0u);
    gates_tree_destroy(t);
    gates_selection_destroy(a.sel);
    return 0;
}
```

## 한 레코드의 필드: 속성 격자

한 레코드에 형식 있는 필드가 많을 때(문서 설정, 검사기에서 고른 개체) `gates_propgrid_create`
(gates/propgrid.h)는 이름과 편집기를 한 줄씩 늘어놓는다. `gates_propgrid_add_text`, `_bool`,
`_choice`, `_number` 는 글 상자, 체크 상자, 선택, 스핀 상자를 만든다. 속성은 분류별로 묶이고 분류마다
접을 수 있는 그룹 상자가 되며, 분류 없는 속성이 맨 앞에 온다. 속성마다 바뀌지 않는 id 가 있다.
`gates_propgrid_editor` 는 그 편집기를 주어 편집기 자신의 함수로 값을 쓰고 읽게 하고, 처리기 하나
(`gates_propgrid_set_handler`)가 사람이 바꾼 것을 모두 VALUE_CHANGED 로 듣는다. 속성 id 는
`ev->result` 에, 값은 `ev->text`, `ev->checked`, `ev->value` 에 담긴다.

<!-- example: manual/examples/ex_05_props.c -->
```c
/* manual example (host): a property grid over a document's settings.
 * expect: 4 properties in 2 categories; property 2 (Pages) is now 13; property 3 (Draft) is now off */
#include <gates/gates.h>

#include <stdio.h>

enum { P_TITLE = 1, P_PAGES, P_DRAFT, P_PAPER };

/* One handler hears every change, by property id. */
static void on_property(gates_tree_t *tree, const gates_event_t *ev, void *user) {
    (void)tree;
    (void)user;
    if (ev->result == P_PAGES) printf("property %u (Pages) is now %lld; ", ev->result, (long long)ev->value);
    if (ev->result == P_DRAFT) printf("property %u (Draft) is now %s\n", ev->result, ev->checked ? "on" : "off");
}

int main(void) {
    gates_tree_t *t = nullptr;
    if (!gates_is_ok(gates_tree_create(&(gates_tree_desc_t){0}, &t))) return 1;
    gates_node_t grid;
    const gates_option_t papers[] = { { .id = 1, .label = GATES_STR_INIT("A4") }, { .id = 2, .label = GATES_STR_INIT("Letter") } };
    gates_range_t pages = { .min = 1, .max = 999, .value = 12 };
    if (!gates_is_ok(gates_propgrid_create(t, gates_tree_root(t), &grid)) ||
        !gates_is_ok(gates_propgrid_add_text(t, grid, GATES_STR("Document"), P_TITLE, GATES_STR("Title"), GATES_STR("Notes"))) ||
        !gates_is_ok(gates_propgrid_add_number(t, grid, GATES_STR("Document"), P_PAGES, GATES_STR("Pages"), &pages)) ||
        !gates_is_ok(gates_propgrid_add_bool(t, grid, GATES_STR("Print"), P_DRAFT, GATES_STR("Draft"), true)) ||
        !gates_is_ok(gates_propgrid_add_choice(t, grid, GATES_STR("Print"), P_PAPER, GATES_STR("Paper"), papers, 2, 1)) ||
        !gates_is_ok(gates_propgrid_set_handler(t, grid, on_property, nullptr)) ||
        !gates_is_ok(gates_layout_run(t, (gates_size_t){ 320, 320 }, gates_text_backend_builtin()))) {
        return 1;
    }
    printf("%u properties in %d categories; ", gates_propgrid_count(t, grid),
           !gates_node_eq(gates_propgrid_category(t, grid, GATES_STR("Print")), GATES_NODE_NULL) ? 2 : 1);

    /* A person steps Pages up in its spin box, then turns Draft off with Space. */
    gates_tree_set_focus(t, gates_node_first_child(t, gates_propgrid_editor(t, grid, P_PAGES)));
    gates_key_event_t up = { .key = GATES_KEY_UP, .down = true };
    (void)gates_input_key(t, &up);
    gates_tree_set_focus(t, gates_propgrid_editor(t, grid, P_DRAFT));
    gates_key_event_t space = { .key = GATES_KEY_SPACE, .down = true };
    (void)gates_input_key(t, &space);
    space.down = false;
    (void)gates_input_key(t, &space);
    (void)gates_tree_dispatch_events(t, 0);
    gates_tree_destroy(t);
    return 0;
}
```

## 모델의 규칙

모델 콜백은 UI 스레드에서 돌고, 이벤트 전달 중이나 다른 콜백 안에서는 돌지 않으며,
`gates_view_set_model(view, nullptr)` 이 돌아온 뒤에는 불리지 않는다. 칸의 글은 모델을 다음에 부를
때까지 빌린 것이다. 모델은 `gates_view_model_changed` 로 알리지 않고 그 사이에 바뀌어서는 안 된다.
`set_cell` 만은 모델을 바꿔도 되는 콜백이다(뷰가 그 뒤에 다시 읽는다).
