#include "App.hpp"
#include "model/Shortcuts.hpp"

#include "Shell.hpp"
#include "Appearance.hpp"
#include "Css.hpp"
#include "Log.hpp"
#include "Look.hpp"

#include <gdkmm/display.h>
#include <gtkmm/cssprovider.h>
#include <gtkmm/icontheme.h>
#include <gtkmm/stylecontext.h>

#include <vector>

// The RESOURCE-PIPELINE paradigm's build-side seam (Cairn). The icons and
// look.css ship in a compiled-in GResource bundle (resources/whip.gresource.xml
// -> whip-resources.c). Declared extern "C" because that generated source
// compiles as C. (docs/resources-and-dialog-lifetime.md)
extern "C" GResource* whip_resources_get_resource(void);

namespace whip {

Glib::RefPtr<App> App::create() {
    log::init();   // area loggers up before anything logs
    return Glib::make_refptr_for_instance(new App());
}

App::App() : Gtk::Application("io.github.scott8420.Whip") {}

// The SHORTCUT-REGISTRY paradigm: accelerators bind here, from the same list
// ShortcutsDialog renders, so a key and its advertised row cannot drift.
// Doc-only rows (gestures, keys the window hears itself) carry no action.
void App::on_startup() {
    Gtk::Application::on_startup();
    for (const auto& s : model::shortcut_registry()) {
        if (s.action.empty() || s.accels.empty()) continue;
        std::vector<Glib::ustring> accels(s.accels.begin(), s.accels.end());
        set_accels_for_action(s.action, accels);
    }
}

void App::on_activate() {
    ensure_shell().present();
}

// One window, ever. A closed window comes back: it left the application on
// close, so it is re-added.
Shell& App::ensure_shell() {
    if (m_shell) {
        if (!m_shell->get_application()) add_window(*m_shell);
        return *m_shell;
    }

    // The bundle first: look::install loads look.css out of it.
    g_resources_register(whip_resources_get_resource());

    // Light/dark, before any window (Appearance.hpp). With the look on, the
    // skin is dark always and install() asks GTK for dark; with it off, Whip
    // follows the desktop.
    if (look::enabled()) look::install();
    else                 appearance::follow_system();

    // The app's own small stylesheet (Css.hpp): things both shells share.
    if (auto display = Gdk::Display::get_default()) {
        auto css = Gtk::CssProvider::create();
        css->load_from_data(WHIP_CSS);
        Gtk::StyleContext::add_provider_for_display(
            display, css, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
        // GTK appends scalable/apps/ to this itself.
        Gtk::IconTheme::get_for_display(display)->add_resource_path("/io/github/scott8420/Whip/icons");
    }

    m_shell = new Shell();       // lifetime owned by the application
    add_window(*m_shell);
    m_shell->build_ui();
    if (auto lg = log::get(log::Area::App)) lg->info("Whip window built");
    return *m_shell;
}

}  // namespace whip
