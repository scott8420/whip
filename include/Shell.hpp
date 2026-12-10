#pragma once
#include "widgets/Widgets.hpp"
#include "model/Theme.hpp"
#include "model/Undo.hpp"
#include "ColoursPage.hpp"
#include "DrivesPage.hpp"
#include "ProbePage.hpp"
#include "IsoPage.hpp"
#include "HealthPage.hpp"
#include "UsagePage.hpp"
#include "FstabPage.hpp"
#include "model/Fstab.hpp"
#include "NewPartDialog.hpp"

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
//   Start-up -- (s008) the fstab page's handlers and helpers, together
//               because they share one draft.          src/Shell_fstab.cpp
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
//   "What does Format do?"                -> FormatDialog.cpp + UDisks.cpp (format_drive)
//                                            + model/Format.cpp (the plan, the checks)
//   "What does Save on Start-up do?"      -> Shell_fstab.cpp (on_fstab_save) + UDisks.cpp
//                                            (fstab_apply) + model/Fstab.cpp (changes)
//   "Where are the details-panel words?"  -> model/Help.cpp (DetailsPanel only lays them out)
//   "How does a page get its colours?"    -> Shell_handlers.cpp (on_nav: .page-<id>)
//                                            + Shell_helpers.cpp (apply_theme)
// ─────────────────────────────────────────────────────────────────────────────
namespace whip {

class AboutWindow;
class FormatDialog;
class FstabDialog;
class FstabSaveDialog;
class ShortcutsDialog;
class UDisks;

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
    void on_drives_action(const std::string& a, DrivesPage::Target t);  // category: handler: a details-panel button
    void on_format(int drive);                   // category: handler: the format dialog for a removable drive
    void on_mount();                             // category: handler: mount the menu's partition (UDisks2)
    void on_unmount(bool force);                 // category: handler: unmount it; force asks first
    void unmount_failed(const std::string& block, const std::string& error);  // category: handler: who holds it + Force
    void on_delete_part();                       // category: handler: delete the menu's partition (asks first)
    void on_new_part();                          // category: handler: a partition in the menu's free space
    void on_write_iso(int drive);                // category: handler: the Write ISO page, this drive chosen
    void on_usage();                             // category: handler: the menu's mounted partition on the Usage page
    void on_health();                            // category: handler: read every drive's health (UDisks2 / fixtures)
    void on_smartctl(const std::string& path);   // category: handler: pkexec smartctl -j -x, on a worker
    void on_health_menu(const std::string& path, Gtk::Widget& at, double x, double y);  // category: handler
    void on_probe();                             // category: handler: probe USB storage + read the kernel log
    void on_probe_menu(int i, Gtk::Widget& at, double x, double y);  // category: handler
    void on_probe_copy(int i);                   // category: handler: one stick's report (-1: all) to the clipboard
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

    // ── start-up (fstab) ───────────────────────────────────────────────────
    void on_fstab_read(bool fresh);              // category: start-up: read /etc/fstab (fresh: forget the draft)
    void on_fstab_add(const model::Volume* pick);  // category: start-up: the dialog, this volume chosen
    void on_fstab_change(int id);                // category: start-up: the dialog on a line
    void on_fstab_remove(int id);                // category: start-up: one undoable step
    void on_fstab_restore(int id);               // category: start-up: a removed line back, before Save
    void on_fstab_discard();                     // category: start-up: the draft back to the file, one step
    void on_fstab_save();                        // category: start-up: preview + findmnt, then UDisks
    void on_fstab_mount(int id);                 // category: start-up: Mount now (the saved line)
    void on_fstab_menu(int id, Gtk::Widget& at, double x, double y);  // category: start-up
    void on_fstab_for_volume();                  // category: start-up: the Drives menu's "Mount at start-up…"
    void fstab_show();                           // category: start-up: the page from the draft + drives
    std::vector<std::string> fstab_mounted() const;  // category: start-up: mount points in use now
    int  fstab_entry_for(const model::Volume& v) const;  // category: start-up: the draft line naming v, or 0

    // ── helpers ────────────────────────────────────────────────────────────
    void read_drives();                          // category: helper: run lsblk, parse, show
    void queue_read_drives();                    // category: helper: one re-read per burst of UDisks2 signals
    std::string read_kernel_log(std::string& note) const;  // category: helper: journalctl -k, else dmesg
    void health_arrived(const std::string& path, model::SmartData s);  // category: helper: page + details panel
    void probe_tick();                           // category: helper: while the probe shows, re-probe on change
    std::string view_file() const;               // category: helper: ~/.config/whip/view.json
    void load_view();                            // category: helper: which drive cards are folded
    void save_view();                            // category: helper: tmp + rename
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
    ProbePage   m_probe;
    IsoPage     m_iso;      // s005: Write ISO
    HealthPage  m_health;   // s006: SMART
    UsagePage   m_usage;    // s007: what fills a filesystem
    FstabPage   m_fstab;    // s008: start-up mounts
    ColoursPage m_colours;

    // Right-click menus. Each popover is parented to m_body once and aimed
    // with set_pointing_to; the target is remembered for the action.
    Gtk::PopoverMenu                    m_part_menu;
    Gtk::PopoverMenu                    m_colour_menu;
    Gtk::PopoverMenu                    m_probe_menu;
    Glib::RefPtr<Gio::SimpleActionGroup> m_probe_actions;
    int                                 m_probe_target = -1;
    Gtk::PopoverMenu                    m_health_menu;
    Glib::RefPtr<Gio::SimpleActionGroup> m_health_actions;
    std::string                         m_health_target;
    Glib::RefPtr<Gio::Menu>             m_part_model;
    Glib::RefPtr<Gio::SimpleActionGroup> m_part_actions;
    Glib::RefPtr<Gio::SimpleActionGroup> m_colour_actions;
    DrivesPage::Target                  m_menu_target;
    std::string                         m_colour_target;

    // s008: the fstab draft (the store, then its own journal: Ctrl+Z on the
    // Start-up page undoes a line, elsewhere a colour).
    model::FstabDraft                  m_fstab_draft;
    model::Journal<model::FstabDraft>  m_fstab_journal{m_fstab_draft};
    std::string                        m_fstab_error;     // the file couldn't be read
    std::string                        m_fstab_fixture;   // WHIP_FSTAB_FILE: read it, never save
    bool                               m_fstab_read = false;
    std::vector<model::Drive>          m_all_drives;      // the last reading, every device
    Gtk::PopoverMenu                   m_fstab_menu;
    Glib::RefPtr<Gio::Menu>            m_fstab_model;
    Glib::RefPtr<Gio::SimpleActionGroup> m_fstab_actions;
    int                                m_fstab_target = 0;
    std::unique_ptr<FstabDialog>       m_fstab_edit;
    std::unique_ptr<FstabSaveDialog>   m_fstab_save;

    Glib::RefPtr<Gio::Menu>         m_edit_menu;   // Undo / Redo, re-labelled live
    Glib::RefPtr<Gio::SimpleAction> m_act_undo, m_act_redo;

    std::unique_ptr<UDisks>          m_udisks;   // the one door for changes (built on first use)
    std::unique_ptr<FormatDialog>    m_format;   // per use: a fresh one per drive
    std::unique_ptr<NewPartDialog>   m_newpart;  // per use
    sigc::connection                 m_reread;   // the pending debounced re-read
    sigc::connection                 m_probe_timer;  // only while the probe page shows
    std::string                      m_probe_sig;    // what was plugged in at the last probe
    std::unique_ptr<AboutWindow>     m_about;
    std::unique_ptr<ShortcutsDialog> m_shortcuts;
};

}  // namespace whip
