#pragma once
#include "widgets/Widgets.hpp"
#include "DetailsPanel.hpp"
#include "model/Drives.hpp"
#include "model/Theme.hpp"
#include "model/View.hpp"

#include <sigc++/signal.h>

#include <memory>
#include <map>
#include <string>
#include <vector>

// ─────────────────────────────────────────────────────────────────────────────
// DrivesPage -- the Drives page: a hero line, then one card per drive. A card
// is the drive's heading (title, bus, size, partition table, device), its
// DiskMap, and one row per slice of the map. The map and the rows are two
// views of one selection: click either, both follow.
//
// The right side is the DetailsPanel (s002). Read-only in s001; It shows what model::parse_lsblk found and reports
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

    // s006: the Health page's verdict per drive path, for the details panel.
    void set_health(std::map<std::string, std::pair<std::string, std::string>> h);
    void repaint_colours();   // the Theme changed: maps and swatches redraw
    void set_show_loops(bool on) { m_loops = on; }   // WHIP_SHOW_LOOP=1: the test bench
    bool show_loops() const { return m_loops; }

    // Folding (s003): a card folds to its heading. The page keeps the
    // choices; the Shell loads and saves them (~/.config/whip/view.json) and
    // hears every change on signal_folds_changed. Not undoable: view state.
    void set_folds(model::Folds f) { m_folds = std::move(f); }
    const model::Folds& folds() const { return m_folds; }
    bool folded(int drive) const;
    void set_folded(int drive, bool folded);
    void fold_all(bool folded);
    sigc::signal<void()>& signal_folds_changed() { return m_sig_folds; }

    // A button in the details panel: (action, the selection it was for).
    sigc::signal<void(std::string, Target)>& signal_action() { return m_sig_action; }

    // (target, widget to aim at, x, y in that widget)
    sigc::signal<void(Target, Gtk::Widget&, double, double)>& signal_menu() { return m_sig_menu; }

private:
    struct Card;
    void build_card(int index);
    void select(Target t);
    void paint_details();
    void paint_fold(int index);

    const model::Theme&        m_theme;
    std::vector<model::Drive>  m_drives;
    std::vector<std::unique_ptr<Card>> m_cards;
    Target                     m_sel;
    model::Folds               m_folds;
    bool                       m_loops = false;
    std::map<std::string, std::pair<std::string, std::string>> m_health;

    widgets::Label          m_title;
    widgets::Label          m_sub;
    widgets::ScrolledWindow m_scroll;
    widgets::Box            m_list;    // the cards
    widgets::Box            m_left;    // hero + cards
    DetailsPanel            m_details;

    sigc::signal<void(Target, Gtk::Widget&, double, double)> m_sig_menu;
    sigc::signal<void(std::string, Target)>                  m_sig_action;
    sigc::signal<void()>                                     m_sig_folds;
};

}  // namespace whip
