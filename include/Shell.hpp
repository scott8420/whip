#pragma once
#include "widgets/Widgets.hpp"
#include "model/Theme.hpp"
#include "model/Undo.hpp"
#include "ColoursPage.hpp"
#include "DrivesPage.hpp"

#include <gtkmm/applicationwindow.h>
#include <gtkmm/cssprovider.h>
#include <gtkmm/popovermenu.h>
#include <giomm/menu.h>
#include <giomm/simpleaction.h>
#include <giomm/simpleactiongroup.h>

#include <memory>
#include <string>

// ─────────────────────────────────────────────────────────────────────────────
// Shell -- the app window, split across TUs by CATEGORY OF CODE (Cairn's
// split-class stone; CANON "the header is the index"). Every method carries a
// trailing `// category: ...` tag naming the file its body lives in.
//
//   Zones    -- construction of named regions: window, header, sidebar, pages,
//               menus.                                  src/Shell_zones.cpp
//   Bindings -- actions, action groups, window keys.    src/Shell_bindings.cpp
//   Handlers -- on_*: what a user action does.          src/Shell_handlers.cpp
//   Helpers  -- sync / orchestration the others call.   src/Shell_helpers.cpp
//   Glue     -- the ctor + build_ui().                  src/Shell.cpp
//
// Finding things
// --------------
//   "Where are the drives read?"          -> Shell_helpers.cpp  (read_drives)
//   "What's on a partition's menu?"       -> Shell_zones.cpp    (build_popovers)
//                                            + Shell_handlers.cpp (on_drives_menu)
//   "Where does a colour change go?"      -> Shell_handlers.cpp (on_colour_pick: the journal)
//   "Where is the colour file?"           -> Shell_helpers.cpp  (theme_file / save_theme)
//   "Where does Ctrl+Z go?"               -> Shell_bindings.cpp (window keys)
//                                            + Shell_handlers.cpp (on_undo / on_redo)
//   "How does a page get its colours?"    -> Shell_handlers.cpp (on_nav: .page-<id>)
//                                            + Shell_helpers.cpp (apply_theme)
// ─────────────────────────────────────────────────────────────────────────────
namespace whip {

class AboutWindow;
class ShortcutsDialog;

class Shell : public Gtk::ApplicationWindow {
public:
    Shell();
    ~Shell() override;

    void build_ui();                             // category: glue

private:
    // ── zones ──────────────────────────────────────────────────────────────
    void build_shell();                          // category: zone: header + sidebar | stack
    void build_nav();                            // category: zone: the look's sidebar from model::look::whip_nav()
    void build_pages();                          // category: zone: Drives, Colours
    Glib::RefPtr<Gio::Menu> build_menu();        // category: zone: the hamburger
    void build_popovers();                       // category: zone: right-click menus (drive / partition, colour)

    // ── bindings ───────────────────────────────────────────────────────────
    void bind_actions();                         // category: bindings: win.*, part.*, colour.*, window keys

    // ── handlers ───────────────────────────────────────────────────────────
    void on_refresh();                           // category: handler: read the drives again (F5)
    void on_nav(const std::string& id);          // category: handler: show a page, wear its colours
    void on_drives_menu(DrivesPage::Target t, Gtk::Widget& at, double x, double y);  // category: handler
    void on_part_copy(const std::string& what);  // category: handler: path / uuid / label / serial / model
    void on_part_open();                         // category: handler: the mount point in Files
    void on_colour_menu(const std::string& id, Gtk::Widget& at, double x, double y);  // category: handler
    void on_colour_pick(const std::string& id, model::Rgb c);   // category: handler: one undoable step
    void on_colour_reset();                      // category: handler: the menu's role back to default
    void on_colour_copy();                       // category: handler: its hex to the clipboard
    void on_colour_paste();                      // category: handler: a hex from the clipboard
    void on_colours_reset_all();                 // category: handler: every role, one step
    void on_undo();                              // category: handler: Ctrl+Z / menu
    void on_redo();                              // category: handler: Ctrl+Shift+Z, Ctrl+Y / menu
    void on_dump_registry();                     // category: handler
    void on_about();                             // category: handler: hide-on-close singleton
    void on_shortcuts();                         // category: handler: renders from model::shortcut_registry

    // ── helpers ────────────────────────────────────────────────────────────
    void read_drives();                          // category: helper: run lsblk, parse, show
    std::string theme_file() const;              // category: helper: ~/.config/whip/colours.json (UI resolves; the seam)
    void load_theme();                           // category: helper: not a user choice -> not undoable
    void save_theme();                           // category: helper: tmp + rename
    void apply_theme();                          // category: helper: theme_css -> the provider; pages repaint
    void update_undo_ui();                       // category: helper: Undo / Redo say what they would do
    void popup(Gtk::PopoverMenu& menu, Gtk::Widget& at, double x, double y);  // category: helper
    void copy_text(const std::string& text);     // category: helper: the clipboard + a toast-ish log line
    bool focus_is_text() const;                  // category: helper: a text box keeps its own Ctrl+Z

    // Titlebar: brand logo (start), refresh + hamburger (end).
    widgets::Button     m_logo_button;
    widgets::Button     m_refresh_button;
    widgets::MenuButton m_menu_button;

    // Body: sidebar | stack. With the look on the sidebar is m_nav_pane (built
    // from model data); off, the stock StackSidebar.
    widgets::Box          m_body;
    widgets::Box          m_nav_pane;
    widgets::ListBox      m_nav;
    widgets::StackSidebar m_sidebar;
    widgets::Stack        m_stack;
    std::string           m_page;         // the page showing (its id)

    // The theme: the store, then the journal over it (declaration order: the
    // store first). Every colour change goes through m_journal.run.
    model::Theme                   m_theme;
    model::Journal<model::Theme>   m_journal{m_theme};
    Glib::RefPtr<Gtk::CssProvider> m_theme_css;

    DrivesPage  m_drives;
    ColoursPage m_colours;

    // Right-click menus. Each popover is parented to m_body once and aimed
    // with set_pointing_to; the target is remembered for the action.
    Gtk::PopoverMenu                    m_part_menu;
    Gtk::PopoverMenu                    m_colour_menu;
    Glib::RefPtr<Gio::Menu>             m_part_model;
    Glib::RefPtr<Gio::SimpleActionGroup> m_part_actions;
    Glib::RefPtr<Gio::SimpleActionGroup> m_colour_actions;
    DrivesPage::Target                  m_menu_target;
    std::string                         m_colour_target;

    Glib::RefPtr<Gio::Menu>         m_edit_menu;   // Undo / Redo, re-labelled live
    Glib::RefPtr<Gio::SimpleAction> m_act_undo, m_act_redo;

    std::unique_ptr<AboutWindow>     m_about;
    std::unique_ptr<ShortcutsDialog> m_shortcuts;
};

}  // namespace whip
