#pragma once

namespace whip {

// The app stylesheet both shells share (look on or off), installed once in
// App::ensure_shell at APPLICATION priority. The look's own skin is
// resources/look.css; the user's colours are model::theme_css, laid over both.
//
// No colour literals and no named theme colours here (@window_bg_color is not
// defined by every GTK theme): `currentColor` at an alpha, so these follow
// whatever the window is wearing.
inline const char* WHIP_CSS = R"CSS(
    /* A drive card's partition rows. */
    .part-row { padding: 6px 8px; border-radius: 10px; }
    .part-row:hover { background-color: alpha(currentColor, 0.06); }
    .part-row.selected { background-color: alpha(currentColor, 0.14); }
    .part-name { font-weight: 700; }
    .part-size { font-feature-settings: "tnum"; }
    .mono { font-family: monospace; }

    /* The Colours page. */
    .colour-group { font-weight: 700; margin-top: 14px; }
    .colour-row { padding: 4px 8px; border-radius: 10px; }
    .colour-row:hover { background-color: alpha(currentColor, 0.06); }
    .colour-changed { font-size: 0.85em; opacity: 0.7; }
)CSS";

}  // namespace whip
