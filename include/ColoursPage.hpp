#pragma once
#include "widgets/Widgets.hpp"
#include "model/Theme.hpp"

#include <gtkmm/colordialog.h>
#include <gtkmm/colordialogbutton.h>
#include <gtkmm/label.h>
#include <sigc++/signal.h>

#include <map>
#include <string>

// ─────────────────────────────────────────────────────────────────────────────
// ColoursPage -- every model::roles() colour, grouped, one row each: the
// role's words, its hex, a "changed" mark, and a colour button. Right-click a
// row for Reset / Copy / Paste.
//
// The page never writes the Theme. A pick is reported (signal_pick) and the
// Shell runs it through the journal, so every colour change is one undoable
// step; then the Shell calls refresh() and the page repaints from the Theme.
// m_painting keeps a repaint from reading as a pick.
// ─────────────────────────────────────────────────────────────────────────────
namespace whip {

class Swatch;

class ColoursPage : public widgets::Box {
public:
    explicit ColoursPage(const model::Theme& theme);

    void refresh();                      // every row from the Theme

    sigc::signal<void(std::string, model::Rgb)>& signal_pick() { return m_sig_pick; }
    // (role id, widget to aim at, x, y)
    sigc::signal<void(std::string, Gtk::Widget&, double, double)>& signal_menu() { return m_sig_menu; }
    sigc::signal<void()>& signal_reset_all() { return m_sig_reset_all; }

private:
    struct Row {
        Gtk::ColorDialogButton* button = nullptr;
        Gtk::Label*             hex = nullptr;
        Gtk::Label*             mark = nullptr;
    };

    const model::Theme&             m_theme;
    Glib::RefPtr<Gtk::ColorDialog>  m_dialog;
    std::map<std::string, Row>      m_rows;
    bool                            m_painting = false;

    widgets::Label          m_title;
    widgets::Label          m_sub;
    widgets::Button         m_reset_all;
    widgets::ScrolledWindow m_scroll;
    widgets::Box            m_list;

    sigc::signal<void(std::string, model::Rgb)>                    m_sig_pick;
    sigc::signal<void(std::string, Gtk::Widget&, double, double)>  m_sig_menu;
    sigc::signal<void()>                                           m_sig_reset_all;
};

}  // namespace whip
