#pragma once

namespace whip {

// The app stylesheet both shells share (look on or off), installed once in
// App::ensure_shell at APPLICATION priority. The look's own skin is
// resources/look.css; the user's colours are model::theme_css, laid over both.
//
// No colour literals (but the warning's red) and no named theme colours here (@window_bg_color is not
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

    /* The details panel and the warning box (the Mac's own drive). */
    .details-panel { border-left: 1px solid alpha(currentColor, 0.12);
                     background-color: alpha(black, 0.18); }
    .warning-banner { padding: 10px 12px; border-radius: 12px;
                      background-color: alpha(#f87171, 0.18);
                      border: 1px solid alpha(#f87171, 0.65); }
    .warning-banner image { color: #fca5a5; }

    /* A drive card folded to its heading (s003). */
    .fold-chevron { min-width: 24px; min-height: 24px; padding: 2px; }
    .card.folded { padding-top: 8px; padding-bottom: 8px; }

    /* The USB probe's verdict chip sits on the card. */
    .status-chip.ok   { background-color: alpha(#4ade80, 0.16); }
    .status-chip.note { background-color: alpha(#fbbf24, 0.16); }
    .status-chip.stop { background-color: alpha(#f87171, 0.16); }

    /* The Colours page. */
    .colour-group { font-weight: 700; margin-top: 14px; }
    .colour-row { padding: 4px 8px; border-radius: 10px; }
    .colour-row:hover { background-color: alpha(currentColor, 0.06); }
    .colour-changed { font-size: 0.85em; opacity: 0.7; }
)CSS";

}  // namespace whip
