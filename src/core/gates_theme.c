/* gates_gui_lib - built-in theme profiles: light, dark and high contrast.
 * The only place in the library where widget RGB
 * values live; everything else speaks tokens. Platform-free. */
#include <gates/theme.h>

/* Light and dark are the workspace UI guide's default palette "inanis" (the guide's value
 * file is the source; the comments name each role and colour, and a local check compares them). 0.17.0. */
const gates_theme_t *gates_theme_light(void) {
    static const gates_theme_t light = {
        .colors = {
            [GATES_COLOR_WINDOW_BG]            = { 248, 246, 251, 255 }, /* bg whisper */
            [GATES_COLOR_WINDOW_FG]            = {  34,  30,  44, 255 }, /* fg bastille */
            [GATES_COLOR_PANEL_BG]             = { 238, 234, 244, 255 }, /* bg2 magnolia */
            [GATES_COLOR_PANEL_FG]             = {  34,  30,  44, 255 }, /* fg */
            [GATES_COLOR_CONTROL_BG]           = { 248, 246, 251, 255 }, /* bg */
            [GATES_COLOR_CONTROL_FG]           = {  34,  30,  44, 255 }, /* fg */
            [GATES_COLOR_CONTROL_BORDER]       = { 147, 127, 176, 255 }, /* line-strong purple_mountains_majesty */
            [GATES_COLOR_CONTROL_HOVER_BG]     = { 238, 234, 244, 255 }, /* bg2 */
            [GATES_COLOR_CONTROL_PRESSED_BG]   = { 224, 216, 236, 255 }, /* bg3 snuff */
            [GATES_COLOR_CONTROL_DISABLED_FG]  = { 147, 127, 176, 255 }, /* line-strong (owner 2026-12-11) */
            [GATES_COLOR_SELECTION_BG]         = { 208, 197, 224, 255 }, /* select prelude */
            [GATES_COLOR_SELECTION_FG]         = {  34,  30,  44, 255 }, /* fg */
            [GATES_COLOR_FOCUS_RING]           = { 150,  83,  15, 255 }, /* accent2 hawaiian_tan */
            [GATES_COLOR_OVERLAY_DIM]          = {  34,  30,  44,  72 }, /* fg, translucent */
            [GATES_COLOR_ERROR]                = { 155,  27,  48, 255 }, /* danger paprika */
            [GATES_COLOR_ACCENT]               = {  88,  69, 118, 255 }, /* accent victoria */
            [GATES_COLOR_ACCENT_FG]            = { 255, 255, 255, 255 }, /* accent-fg white */
            [GATES_COLOR_MARK]                 = { 150,  83,  15, 255 }, /* accent2 */
            [GATES_COLOR_MUTED_FG]             = {  89,  80, 102, 255 }, /* muted smoky */
            [GATES_COLOR_HONEY_BG]             = { 242, 176,  74, 255 }, /* honey casablanca */
            [GATES_COLOR_HONEY_FG]             = {  43,  29,   0, 255 }, /* honey-fg brown_tumbleweed */
            [GATES_COLOR_HONEY_SOFT_BG]        = { 251, 235, 198, 255 }, /* honey-soft oasis */
            [GATES_COLOR_OK]                   = {  29, 110,  55, 255 }, /* ok fun_green */
            [GATES_COLOR_WARN]                 = { 133,  84,   0, 255 }, /* warn = honey-text rusty_nail */
        },
        .focus_width = 2,
        .error_width = 2,
    };
    return &light;
}

const gates_theme_t *gates_theme_dark(void) {
    static const gates_theme_t dark = {
        .colors = {
            [GATES_COLOR_WINDOW_BG]            = {  27,  24,  34, 255 }, /* bg vulcan */
            [GATES_COLOR_WINDOW_FG]            = { 230, 225, 238, 255 }, /* fg selago */
            [GATES_COLOR_PANEL_BG]             = {  35,  31,  44, 255 }, /* bg2 baltic_sea */
            [GATES_COLOR_PANEL_FG]             = { 230, 225, 238, 255 }, /* fg */
            [GATES_COLOR_CONTROL_BG]           = {  27,  24,  34, 255 }, /* bg */
            [GATES_COLOR_CONTROL_FG]           = { 230, 225, 238, 255 }, /* fg */
            [GATES_COLOR_CONTROL_BORDER]       = { 114,  99, 147, 255 }, /* line-strong deluge */
            [GATES_COLOR_CONTROL_HOVER_BG]     = {  35,  31,  44, 255 }, /* bg2 */
            [GATES_COLOR_CONTROL_PRESSED_BG]   = {  51,  44,  64, 255 }, /* bg3 blackcurrant */
            [GATES_COLOR_CONTROL_DISABLED_FG]  = { 114,  99, 147, 255 }, /* line-strong (owner 2026-12-11) */
            [GATES_COLOR_SELECTION_BG]         = {  74,  64,  99, 255 }, /* select mulled_wine */
            [GATES_COLOR_SELECTION_FG]         = { 230, 225, 238, 255 }, /* fg */
            [GATES_COLOR_FOCUS_RING]           = { 212, 136,  59, 255 }, /* accent2 brandy_punch */
            [GATES_COLOR_OVERLAY_DIM]          = {   0,   0,   0, 120 }, /* fg, translucent */
            [GATES_COLOR_ERROR]                = { 240, 122, 140, 255 }, /* danger froly */
            [GATES_COLOR_ACCENT]               = { 196, 179, 230, 255 }, /* accent perfume */
            [GATES_COLOR_ACCENT_FG]            = {  27,  24,  34, 255 }, /* accent-fg vulcan */
            [GATES_COLOR_MARK]                 = { 212, 136,  59, 255 }, /* accent2 */
            [GATES_COLOR_MUTED_FG]             = { 170, 161, 184, 255 }, /* muted amethyst_smoke */
            [GATES_COLOR_HONEY_BG]             = { 242, 176,  74, 255 }, /* honey casablanca */
            [GATES_COLOR_HONEY_FG]             = {  27,  24,  34, 255 }, /* honey-fg vulcan */
            [GATES_COLOR_HONEY_SOFT_BG]        = {  59,  49,  30, 255 }, /* honey-soft birch */
            [GATES_COLOR_OK]                   = { 123, 203, 149, 255 }, /* ok de_york */
            [GATES_COLOR_WARN]                 = { 242, 176,  74, 255 }, /* warn = honey casablanca */
        },
        .focus_width = 2,
        .error_width = 2,
    };
    return &dark;
}

/* Relative brightness on a 0..255 scale (integer, good enough to pick a side). */
static int brightness(gates_color_t c) {
    return (c.r * 299 + c.g * 587 + c.b * 114) / 1000;
}

void gates_theme_high_contrast(const gates_system_colors_t *sys, gates_theme_t *out) {
    if (out == nullptr) {
        return;
    }
    /* Classic "High Contrast Black" when the system gives nothing. */
    static const gates_system_colors_t black = {
        .window = { 0, 0, 0, 255 },
        .window_text = { 255, 255, 255, 255 },
        .highlight = { 26, 235, 255, 255 },
        .highlight_text = { 0, 0, 0, 255 },
        .button_face = { 0, 0, 0, 255 },
        .button_text = { 255, 255, 255, 255 },
        .gray_text = { 63, 242, 63, 255 },
        .hotlight = { 255, 255, 0, 255 },
    };
    const gates_system_colors_t *s = sys != nullptr ? sys : &black;
    bool light_bg = brightness(s->window) > 128;
    gates_color_t error = light_bg ? (gates_color_t){ 176, 0, 0, 255 }
                                   : (gates_color_t){ 255, 120, 120, 255 };
    *out = (gates_theme_t){
        .colors = {
            [GATES_COLOR_WINDOW_BG]           = s->window,
            [GATES_COLOR_WINDOW_FG]           = s->window_text,
            [GATES_COLOR_PANEL_BG]            = s->window,
            [GATES_COLOR_PANEL_FG]            = s->window_text,
            [GATES_COLOR_CONTROL_BG]          = s->button_face,
            [GATES_COLOR_CONTROL_FG]          = s->button_text,
            [GATES_COLOR_CONTROL_BORDER]      = s->button_text,
            /* Hover and press keep the colours: a hovered control takes a border in the hot-track
             * colour (gates_i_hover_ring), a press moves the focus ring to it. */
            [GATES_COLOR_CONTROL_HOVER_BG]    = s->button_face,
            [GATES_COLOR_CONTROL_PRESSED_BG]  = s->button_face,
            [GATES_COLOR_CONTROL_DISABLED_FG] = s->gray_text,
            [GATES_COLOR_SELECTION_BG]        = s->highlight,
            [GATES_COLOR_SELECTION_FG]        = s->highlight_text,
            [GATES_COLOR_FOCUS_RING]          = s->hotlight,
            [GATES_COLOR_OVERLAY_DIM]         = { 0, 0, 0, 0 }, /* no dimming: keep contrast */
            [GATES_COLOR_ERROR]               = error,
            [GATES_COLOR_ACCENT]              = s->highlight,
            [GATES_COLOR_ACCENT_FG]           = s->highlight_text,
            [GATES_COLOR_MARK]                = s->hotlight,
            [GATES_COLOR_MUTED_FG]            = s->window_text,
            [GATES_COLOR_HONEY_BG]            = s->highlight,
            [GATES_COLOR_HONEY_FG]            = s->highlight_text,
            [GATES_COLOR_HONEY_SOFT_BG]       = s->window,
            [GATES_COLOR_OK]                  = s->window_text,
            [GATES_COLOR_WARN]                = error,
        },
        .focus_width = 3,
        .error_width = 3,
    };
}
