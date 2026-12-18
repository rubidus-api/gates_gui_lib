# 9장 - 테마, 단위, 배율

헤더: `gates/theme.h`, `gates/geometry.h`, `gates/draw.h`, `gates/render.h`, `gates/text.h`.

## 논리 단위

API 의 모든 좌표와 크기는 논리 단위, 1/96 인치다. 배치 값, 노드 사각형, 바라는 크기, 창 크기,
포인터 위치가 다 그렇다. 창은 가장자리에서 한 번 바꾼다. 그릴 때는 장치 픽셀로, 포인터를 알릴 때는
다시 단위로 바꾼다. 그래서 같은 프로그램이 100 % 화면과 200 % 화면에서 같은 실제 크기다.
`gates_px` 와 `gates_logical` 이 그 변환이다(정수 단위에서는 정확한 역).

<!-- example: manual/examples/ex_09_units.c -->
```c
/* manual example (host): logical units and themes.
 * expect: 100 units = 150 px at 144 dpi; 150 px = 100 units; light theme: 0 issues */
#include <gates/gates.h>

#include <stdio.h>

int main(void) {
    /* Every coordinate in the API is a logical unit, 1/96 inch. A window
     * scales once, at its edge: to pixels when drawing, back when reading
     * pointer positions. */
    gates_u32 dpi = 144; /* 150 % */
    gates_i32 px = gates_px(100, dpi);
    gates_i32 back = gates_logical(px, dpi);
    /* A theme is checked against the enforced rules: contrast and cues. */
    gates_access_issue_t issues[8];
    gates_u32 n = gates_theme_audit(gates_theme_light(), issues, 8);
    printf("100 units = %d px at %u dpi; %d px = %d units; light theme: %u issues\n", px, dpi, px, back, n);
    return n == 0 ? 0 : 1;
}
```

창은 자기 모니터(모니터별 DPI, 모니터 사이 옮기기), Windows 의 "텍스트 크기" 설정, 응용의 확대
(`gates_window_set_zoom`, 25 % 부터 400 % 까지)를 따른다. 셋 모두 확대한 쪽처럼 화면 전체를 키운다.

## 테마

색은 값이 아니라 토큰(`gates_color_token_t`)이다. 프로그램은 "글자", "포커스", "오류"라고 말하고,
그것이 무슨 색인지는 테마가 말한다. 창은 시스템을 따른다. 밝은 모드와 어두운 모드, 시스템 자신의
색으로 만든 고대비를 따르며, 사람이 바꾸면 곧바로 바뀐다. 제목 표시줄도 따라간다.
`gates_window_set_theme_mode` 는 모드를 고정하고, `gates_window_set_theme` 는 응용의 테마를 정한다.
모든 테마는 10장의 대비·표시 규칙을 지켜야 하며, `gates_theme_audit` 이 테마 하나를 검사한다.

포커스와 오류는 색으로만 보이지 않는다. 포커스 테두리와 오류 테두리에는 너비(적어도 2 단위)가 있어서
어떤 테마에서도 읽힌다. 포커스를 받은 버튼, 선택 상자(choice), 도구 모음 단추는 테마의 너비보다 1 단위 두꺼운 테두리를 그리고, 배경도 칠한다. 컨트롤 배경에
포커스 테두리 색을 5분의 1 섞은 색이고, 배경으로 상태를 보이지 않는 테마(고대비)나 글자 대비가 4.5:1 에
못 미치는 테마에서는 선택 색 짝을 쓴다.

마우스를 올린 것(hover)은 모든 테마에서 보인다. 버튼, 선택 상자, 도구 모음 단추, 메뉴 제목은 hover
배경을 칠한다. hover 에도 시스템 색을 그대로 두는 고대비에서는 포인터 아래의 버튼, 선택 상자, 메뉴
제목이 핫트랙 색(포커스 테두리 색)으로 2 단위 테두리를 그린다. 포커스 테두리보다 얇다. 체크 상자와
포인터 아래의 라디오 줄은 네모 안을 hover 배경으로 칠하고 2 단위 테두리를 그린다. 테두리는 강조 색이고,
고대비에서는 핫트랙 색이다. 꺼진 컨트롤과 줄은 hover 를 보이지 않는다.

기본 밝은 테마와 어두운 테마는 작업공간 UI 지침의 기본 배색("inanis", 0.17.0)이다. 옅은
보라 바탕과 짙은 보라 바탕, 주황 포커스 테두리, 보통 글자를 그대로 둔 옅은 보라 선택, 오류의 빨강이다.
테마에는 컨트롤 토큰 말고도 지침의 역할이 있다.

| 토큰 | 역할 | gates 가 그리는 곳 |
|---|---|---|
| `GATES_COLOR_ACCENT`, `_ACCENT_FG` | 강조와 그 위의 글자 | 범위의 기본 명령(Enter)에 묶인 버튼, 상태 표시(체크 상자와 라디오의 표시, 진행 막대와 슬라이더의 채움, 보기의 체크와 진행 칸, 고른 탭의 윗줄, 켜진 도구 모음 버튼) |
| `GATES_COLOR_MARK` | 표시 | 열의 정렬 표시 |
| `GATES_COLOR_MUTED_FG` | 창 바탕 위의 흐린 글자 | 폼의 도움말 줄 |
| `GATES_COLOR_HONEY_BG`, `_HONEY_FG` | 현재 항목, 찾은 글자 | - (프로그램이 직접 그릴 때) |
| `GATES_COLOR_HONEY_SOFT_BG` | 눈여겨볼 줄이나 칸 | - |
| `GATES_COLOR_OK`, `GATES_COLOR_WARN` | 성공과 주의 글자 | - |

0.17.0 전에 프로그램이 채운 테마에는 이 토큰이 0 으로 남는다. 그러면 `gates_theme_color` 가 예전
토큰으로 답하고(표시와 흐린 글자는 패널 글자, 강조 짝은 선택 짝 등) 기본 버튼을 따로 꾸미지 않는다.
그래서 예전처럼 그려진다. 고대비에서는 기본 버튼을 칠하지 않고 테두리를 1 단위 넓힌다.

## 글꼴

글은 두 글꼴 가운데 하나를 쓴다(`gates/text.h` 의 `gates_font_t`).

| 글꼴 | 무엇 | Windows 에서 |
|---|---|---|
| `GATES_FONT_UI`(기본) | 플랫폼의 UI 글꼴, 비례폭 | 시스템 메시지 글꼴: Segoe UI, 한국어 Windows 에서는 맑은 고딕 |
| `GATES_FONT_MONO` | 고정폭. 코드, 로그, 열을 맞춰야 하는 글 | Consolas |
| 이름 붙은 글꼴(0.12.0) | `gates_font_named` 로 이름을 댄 글꼴 | 그 글꼴을 UI 크기로. 설치되어 있지 않으면 UI 글꼴 |

`gates_node_set_font` 는 노드의 글꼴을 정하고, CSS 의 `font-family` 처럼 그 아래에서 제 글꼴을
정하지 않은 모든 것에도 적용된다. `GATES_FONT_INHERIT` 는 부모의 것으로 돌아가고,
`gates_node_font` 는 실제로 쓰이는 글꼴을 읽는다. 패널에 정하면 한 구역 전체가 바뀌고, 뷰 하나에
정하면 로그 하나가 바뀐다. 대화상자와 메뉴는 창의 루트 아래에 있지 않으므로, 따로 정하지 않으면
UI 글꼴에서 시작한다.

이름으로 글꼴을 정하는 길(0.12.0)은 둘이다. **전체를 한 글꼴로** 하려면 응용의 UI 글꼴을 정한다.
만들 때는 `gates_app_desc_t.ui_font`, 실행 중에는 `gates_app_set_ui_font(app, name)` 이다(설정 화면의
글꼴 고르기. 설치되지 않은 글꼴이면 `PROVEN_ERR_NOT_FOUND` 를 돌려주고, 빈 이름은 시스템 글꼴로
돌아간다). `GATES_FONT_UI` 를 쓰는 모든 것이, 대화상자와 메뉴까지, 그 글꼴을 시스템 UI 크기로 쓴다.
**요소마다 글꼴을** 정하려면 `gates_font_named(name, &face)` 로 이름을 한 번 등록하고, 그 face 를
`GATES_FONT_MONO` 처럼 정한다. 노드 하나에, 패널에 정하면 한 구역에, 루트에 정하면 창 전체에 적용된다.
같은 이름은 늘 같은 face 를 준다. 이름은 `GATES_FONT_NAMED_MAX`(62)개까지다. 이름은 시스템의 글꼴
패밀리 이름이고, 영어 이름도 시스템 언어 이름도 된다(Windows 에서 "Malgun Gothic" 과 "맑은 고딕" 이
둘 다 된다).

```c
gates_app_desc_t desc = { .ui_font = GATES_STR("Malgun Gothic") };  /* one face for the program */
gates_font_t serif;
if (gates_is_ok(gates_font_named(GATES_STR("Georgia"), &serif))) {
    (void)gates_node_set_font(tree, quote, serif);                  /* one element */
}
```

크기(0.10.0)는 시스템 글자 크기의 백분율이라 사람이 고른 Windows "텍스트 크기"를 그대로 따른다.
`gates_node_set_font_size(tree, node, percent)` 는 `GATES_FONT_SIZE_MIN`(50)부터 `GATES_FONT_SIZE_MAX`(400)
사이로 크기를 정한다. 흔히 쓰는 값은 `GATES_FONT_SIZE_SMALL`(85), `GATES_FONT_SIZE_LARGE`(125),
`GATES_FONT_SIZE_HEADING`(150)이고, 0 은 부모의 것으로 돌아간다. 크기는 글꼴처럼 물려받지만 글꼴과는
따로다. 제목 패널 안의 MONO 뷰는 150 % 고정폭이다. 노드가 재고 그리는 모든 것이 그 크기를 따른다. 글,
줄과 행의 높이, 캐럿, 텍스트 상자의 `cols` 가 그렇다. `gates_node_font_size` 는 실제 크기를 읽고,
`gates_node_font` 는 글꼴과 크기를 함께 돌려준다(`gates_font_face`, `gates_font_percent`).

```c
(void)gates_node_set_font(tree, log_view, GATES_FONT_MONO);            /* aligned log lines */
(void)gates_node_set_font_size(tree, title, GATES_FONT_SIZE_HEADING); /* a page heading */
(void)gates_node_set_font_size(tree, note, GATES_FONT_SIZE_SMALL);    /* small print */
```

## 그리기와 글자 백엔드

창은 트리를 그리기 목록(`gates/draw.h`)에 그리고, 소프트웨어 그리기(`gates/render.h`)가 그것을
픽셀로 바꾼다. 글은 글자 백엔드(`gates/text.h`)를 거친다. 백엔드는 글꼴마다 줄 높이, 평균 글자 폭
(크기 가늠용: 텍스트 상자의 `cols`), 글자마다의 폭을 알린다. 글줄의 폭은 글자 폭의 합과 정확히
같고, 백엔드는 글자를 그 자리에 그린다. 그래서 어느 백엔드에서든, 어느 배율에서든 배치, 그리기,
캐럿, 누른 자리가 서로 맞는다. 내장 백엔드는 모든 글꼴이 고정폭이어서 시험이 결정적으로 돈다(크기는 8 x 16 칸을 늘이고, 이름 붙은 글꼴은 UI 글꼴로 그린다). 직접 만든 백엔드는
`gates_font_face(font)` 로 글꼴을, `gates_font_face_name(font)` 로 이름 붙은 글꼴의 이름을 읽고 `gates_font_percent(font)` 만큼 키운다.
응용은 창의 그리기 콜백에서 제 것을 더 그릴 수 있다. 거기서 위젯 상태를 읽지는 않는다.
