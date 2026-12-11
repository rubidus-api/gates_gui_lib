/* gates_gui_lib - semantic color tokens.
 * Ordinary controls never use hard-coded RGB; they resolve tokens through the
 * active theme (light, dark and high contrast; the window follows the system).
 * Light and dark are the workspace UI guide's default palette
 * "inanis" (0.17.0); the tokens from ACCENT on are that guide's roles.
 * Platform-free. */
#ifndef GATES_THEME_H
#define GATES_THEME_H

#include <gates/draw.h>

typedef enum gates_color_token_t {
    GATES_COLOR_WINDOW_BG,
    GATES_COLOR_WINDOW_FG,
    GATES_COLOR_PANEL_BG,
    GATES_COLOR_PANEL_FG,
    GATES_COLOR_CONTROL_BG,
    GATES_COLOR_CONTROL_FG,
    GATES_COLOR_CONTROL_BORDER,
    GATES_COLOR_CONTROL_HOVER_BG,
    GATES_COLOR_CONTROL_PRESSED_BG,
    GATES_COLOR_CONTROL_DISABLED_FG,
    GATES_COLOR_SELECTION_BG,
    GATES_COLOR_SELECTION_FG,
    GATES_COLOR_FOCUS_RING,
    GATES_COLOR_OVERLAY_DIM,       /* translucent layer behind a modal dialog */
    GATES_COLOR_ERROR,             /* a field whose value was refused */
    /* 0.17.0. A theme that leaves these zero gets an older token's colour
     * (gates_theme_color, below). */
    GATES_COLOR_ACCENT,            /* emphasis: the default command's button, state marks */
    GATES_COLOR_ACCENT_FG,         /* text on ACCENT */
    GATES_COLOR_MARK,              /* marks: a column's sort mark */
    GATES_COLOR_MUTED_FG,          /* quiet text on the window background: help lines */
    GATES_COLOR_HONEY_BG,          /* the current item, found text */
    GATES_COLOR_HONEY_FG,          /* text on HONEY_BG */
    GATES_COLOR_HONEY_SOFT_BG,     /* rows or cells to notice */
    GATES_COLOR_OK,                /* success text */
    GATES_COLOR_WARN,              /* warning text */
    GATES_COLOR_TOKEN_COUNT,
} gates_color_token_t;

typedef struct gates_theme_t {
    gates_color_t colors[GATES_COLOR_TOKEN_COUNT];
    /* Cues that do not rely on colour alone: the focus ring's and an
     * invalid field's border thickness. 0 -> 2. */
    gates_i32 focus_width;
    gates_i32 error_width;
} gates_theme_t;

/* Built-in profiles. Every token is defined in each; text tokens
 * reach 4.5:1 contrast on their backgrounds, borders and cues 3:1. Windows
 * follow the system (dark mode, high contrast) unless the application picks
 * a theme (gates/window.h). */
const gates_theme_t *gates_theme_light(void);
const gates_theme_t *gates_theme_dark(void);

/* The system's high-contrast colours (Win32: GetSysColor of the same names). */
typedef struct gates_system_colors_t {
    gates_color_t window;        /* background */
    gates_color_t window_text;
    gates_color_t highlight;     /* selection background */
    gates_color_t highlight_text;
    gates_color_t button_face;
    gates_color_t button_text;
    gates_color_t gray_text;     /* disabled text */
    gates_color_t hotlight;      /* links, focus */
} gates_system_colors_t;

/* Fills *out with a high-contrast theme from the system's colours (null ->
 * the classic black high-contrast set). Borders and cues are wider. */
void gates_theme_high_contrast(const gates_system_colors_t *sys, gates_theme_t *out);

/* Readers with defaults: a null theme or 0 width gives 2; an unknown token
 * gives a loud magenta; a token from ACCENT on that is all zero (a theme
 * filled before 0.17.0) gives the older token named in gates_theme_color. */
static inline gates_i32 gates_theme_focus_width(const gates_theme_t *theme) {
    return theme != nullptr && theme->focus_width > 0 ? theme->focus_width : 2;
}
static inline gates_i32 gates_theme_error_width(const gates_theme_t *theme) {
    return theme != nullptr && theme->error_width > 0 ? theme->error_width : 2;
}
static inline gates_color_t gates_theme_color(const gates_theme_t *theme,
                                              gates_color_token_t token) {
    if (theme == nullptr || token >= GATES_COLOR_TOKEN_COUNT) {
        return (gates_color_t){ 255, 0, 255, 255 }; /* loud fallback */
    }
    gates_color_t c = theme->colors[token];
    if (token >= GATES_COLOR_ACCENT && c.r == 0 && c.g == 0 && c.b == 0 && c.a == 0) {
        static const gates_color_token_t from[] = {
            GATES_COLOR_SELECTION_BG,      /* ACCENT */
            GATES_COLOR_SELECTION_FG,      /* ACCENT_FG */
            GATES_COLOR_PANEL_FG,          /* MARK (the sort mark's colour before 0.17.0) */
            GATES_COLOR_PANEL_FG,          /* MUTED_FG (a help line's colour before 0.17.0) */
            GATES_COLOR_SELECTION_BG,      /* HONEY_BG */
            GATES_COLOR_SELECTION_FG,      /* HONEY_FG */
            GATES_COLOR_CONTROL_HOVER_BG,  /* HONEY_SOFT_BG */
            GATES_COLOR_WINDOW_FG,         /* OK */
            GATES_COLOR_ERROR,             /* WARN */
        };
        static_assert(sizeof from / sizeof from[0] == GATES_COLOR_TOKEN_COUNT - GATES_COLOR_ACCENT,
                      "a fallback for every token from ACCENT on");
        return theme->colors[from[token - GATES_COLOR_ACCENT]];
    }
    return c;
}

#endif /* GATES_THEME_H */
