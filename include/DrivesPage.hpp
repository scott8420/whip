#pragma once
#include "widgets/Widgets.hpp"
#include "model/Drives.hpp"
#include "model/Theme.hpp"

#include <sigc++/signal.h>

#include <memory>
#include <string>
#include <vector>

// ─────────────────────────────────────────────────────────────────────────────
// DrivesPage -- the Drives page: a hero line, then one card per drive. A card
// is the drive's heading (title, bus, size, partition table, device), its
// DiskMap, and one row per slice of the map. The map and the rows are two
// views of one selection: click either, both follow.
//
// Read-only in s001. It shows what model::parse_lsblk found and reports
// right-clicks upward (signal_menu); the Shell owns the menu and its actions,
// the same way it will own the partition jobs when they come.
// ─────────────────────────────────────────────────────────────────────────────
namespace whip {

class DiskMap;
class Swatch;

class DrivesPage : public widgets::Box {
public:
    // What a menu is for: a drive (seg == -1) or one slice of its map.
    struct Target {
        int drive = -1;
        int seg   = -1;
        bool operator==(const Target&) const = default;
    };

    explicit DrivesPage(const model::Theme& theme);
    ~DrivesPage() override;

    // Take a fresh reading. `error` non-empty: say it instead of the cards.
    // The selection survives when the same device is still there.
    void show(std::vector<model::Drive> drives, const std::string& error);

    const model::Drive*   drive(int i) const;
    const model::Segment* segment(Target t) const;
    Target                selected() const { return m_sel; }

    void repaint_colours();   // the Theme changed: maps and swatches redraw

    // (target, widget to aim at, x, y in that widget)
    sigc::signal<void(Target, Gtk::Widget&, double, double)>& signal_menu() { return m_sig_menu; }

private:
    struct Card;
    void build_card(int index);
    void select(Target t);

    const model::Theme&        m_theme;
    std::vector<model::Drive>  m_drives;
    std::vector<std::unique_ptr<Card>> m_cards;
    Target                     m_sel;

    widgets::Label          m_title;
    widgets::Label          m_sub;
    widgets::ScrolledWindow m_scroll;
    widgets::Box            m_list;    // the cards

    sigc::signal<void(Target, Gtk::Widget&, double, double)> m_sig_menu;
};

}  // namespace whip
