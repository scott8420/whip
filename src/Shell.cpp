#include "Shell.hpp"
#include "AboutWindow.hpp"      // complete type for ~unique_ptr<AboutWindow> in ~Shell()
#include "ShortcutsDialog.hpp"  // ditto
#include "Log.hpp"

// Shell.cpp -- GLUE. The ctor and the ordered build_ui() pass live here; every
// other method body lives in a category file (see the index in Shell.hpp).

namespace whip {

Shell::Shell()
    : m_logo_button("shell.logo_button"),
      m_refresh_button("shell.refresh_button"),
      m_menu_button("shell.menu_button"),
      m_body("shell.body", Gtk::Orientation::HORIZONTAL),
      m_nav_pane("shell.nav_pane", Gtk::Orientation::VERTICAL),
      m_nav("shell.nav"),
      m_sidebar("shell.sidebar"),
      m_stack("shell.stack"),
      m_drives(m_theme),
      m_colours(m_theme) {
    set_name("shell.window");
    // The one-door guard: a Theme write outside the journal is a stray.
    m_theme.set_door([this] { return m_journal.open(); });
}

// The popovers were parented by hand (set_parent), so they are unparented by
// hand before the body they hang from goes.
Shell::~Shell() {
    if (m_part_menu.get_parent()) m_part_menu.unparent();
    if (m_colour_menu.get_parent()) m_colour_menu.unparent();
}

// The ordered pass: load what persists, construct, bind, paint, read.
void Shell::build_ui() {
    load_theme();      // helper: before anything paints with it
    build_shell();     // zone
    build_pages();     // zone
    build_popovers();  // zone
    bind_actions();    // bindings
    apply_theme();     // helper
    on_nav("drives");
    read_drives();     // helper: the first reading
}

}  // namespace whip
