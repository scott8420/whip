#include "Shell.hpp"
#include "Log.hpp"
#include "Look.hpp"
#include "model/Look.hpp"

#include <gtkmm/headerbar.h>
#include <gtkmm/listboxrow.h>

// Shell_zones.cpp -- ZONES: the named regions of the window, built once.

namespace whip {

void Shell::build_shell() {  // zone
    set_title("Whip");
    set_default_size(1040, 760);
    if (look::enabled()) add_css_class("look");

    auto* hb = Gtk::make_managed<Gtk::HeaderBar>();
    m_logo_button.set_icon_name("whip-logo-symbolic");
    m_logo_button.set_has_frame(false);
    m_logo_button.set_tooltip_text("About Whip");
    m_logo_button.set_action_name("win.about");
    hb->pack_start(m_logo_button);

    m_menu_button.set_icon_name("open-menu-symbolic");
    m_menu_button.set_menu_model(build_menu());
    m_menu_button.set_tooltip_text("Menu");
    hb->pack_end(m_menu_button);

    m_refresh_button.set_icon_name("view-refresh-symbolic");
    m_refresh_button.set_tooltip_text("Read the drives again  (F5)");
    m_refresh_button.set_action_name("win.refresh");
    hb->pack_end(m_refresh_button);
    set_titlebar(*hb);

    m_stack.set_hexpand(true);
    m_stack.set_vexpand(true);
    m_stack.set_transition_type(Gtk::StackTransitionType::CROSSFADE);

    if (look::enabled()) {
        build_nav();
        m_body.append(m_nav_pane);
    } else {
        m_sidebar.set_stack(m_stack);
        m_body.append(m_sidebar);
        m_stack.property_visible_child_name().signal_changed().connect([this] {
            on_nav(m_stack.get_visible_child_name());
        });
    }
    m_body.append(m_stack);
    set_child(m_body);
}

// The look's sidebar, built from model::look::whip_nav(): a brand line, then
// section headers (not selectable) and pages. The row's name is the page id.
void Shell::build_nav() {  // zone
    m_nav_pane.add_css_class("sidebar-pane");
    m_nav_pane.set_size_request(210, -1);

    auto* brand = Gtk::make_managed<widgets::Label>(widgets::unregistered, "shell.nav.brand", "Whip");
    brand->add_css_class("sidebar-brand");
    brand->set_xalign(0);
    m_nav_pane.append(*brand);

    m_nav.set_selection_mode(Gtk::SelectionMode::SINGLE);
    m_nav.set_vexpand(true);
    for (const auto& e : model::look::whip_nav()) {
        auto* row = Gtk::make_managed<Gtk::ListBoxRow>();
        if (e.section) {
            auto* l = Gtk::make_managed<widgets::Label>(widgets::unregistered, "shell.nav.section", e.title);
            l->add_css_class("sidebar-section");
            l->set_xalign(0);
            row->set_child(*l);
            row->set_selectable(false);
            row->set_activatable(false);
            row->add_css_class("section-row");
        } else {
            row->set_name(e.id);
            auto* box = Gtk::make_managed<widgets::Box>(widgets::unregistered, "shell.nav." + e.id,
                                                        Gtk::Orientation::HORIZONTAL, 10);
            auto* icon = Gtk::make_managed<widgets::Image>(widgets::unregistered, "shell.nav." + e.id + ".icon");
            icon->set_from_icon_name(e.icon);
            box->append(*icon);
            auto* l = Gtk::make_managed<widgets::Label>(widgets::unregistered, "shell.nav." + e.id + ".title", e.title);
            l->set_xalign(0);
            box->append(*l);
            row->set_child(*box);
        }
        m_nav.append(*row);
    }
    m_nav.signal_row_selected().connect([this](Gtk::ListBoxRow* row) {
        if (row && row->get_selectable()) on_nav(row->get_name());
    });
    m_nav_pane.append(m_nav);
}

void Shell::build_pages() {  // zone
    m_stack.add(m_drives, "drives", "Drives");
    m_stack.add(m_probe, "probe", "USB probe");
    m_stack.add(m_iso, "iso", "Write ISO");
    m_stack.add(m_health, "health", "Health");
    m_stack.add(m_usage, "usage", "Usage");
    m_stack.add(m_fstab, "fstab", "Start-up");
    m_stack.add(m_colours, "colours", "Colours");

    m_drives.signal_menu().connect(sigc::mem_fun(*this, &Shell::on_drives_menu));
    m_drives.signal_action().connect(sigc::mem_fun(*this, &Shell::on_drives_action));
    m_drives.signal_folds_changed().connect(sigc::mem_fun(*this, &Shell::save_view));
    m_probe.signal_probe().connect(sigc::mem_fun(*this, &Shell::on_probe));
    m_probe.signal_copy_all().connect([this] { on_probe_copy(-1); });
    m_probe.signal_menu().connect(sigc::mem_fun(*this, &Shell::on_probe_menu));
    m_usage.signal_copy().connect(sigc::mem_fun(*this, &Shell::copy_text));
    m_health.signal_read_again().connect(sigc::mem_fun(*this, &Shell::on_health));
    m_health.signal_copy_all().connect([this] { copy_text(m_health.report()); });
    m_health.signal_smartctl().connect(sigc::mem_fun(*this, &Shell::on_smartctl));
    m_health.signal_menu().connect(sigc::mem_fun(*this, &Shell::on_health_menu));
    m_fstab.signal_add().connect([this] { on_fstab_add(nullptr); });
    m_fstab.signal_save().connect(sigc::mem_fun(*this, &Shell::on_fstab_save));
    m_fstab.signal_discard().connect(sigc::mem_fun(*this, &Shell::on_fstab_discard));
    m_fstab.signal_copy().connect([this] { copy_text(m_fstab_draft.preview()); });
    m_fstab.signal_reread().connect([this] { on_fstab_read(false); });
    m_fstab.signal_change().connect(sigc::mem_fun(*this, &Shell::on_fstab_change));
    m_fstab.signal_menu().connect(sigc::mem_fun(*this, &Shell::on_fstab_menu));
    m_iso.signal_done().connect(sigc::mem_fun(*this, &Shell::queue_read_drives));
    m_colours.signal_pick().connect(sigc::mem_fun(*this, &Shell::on_colour_pick));
    m_colours.signal_menu().connect(sigc::mem_fun(*this, &Shell::on_colour_menu));
    m_colours.signal_reset_all().connect(sigc::mem_fun(*this, &Shell::on_colours_reset_all));
}

Glib::RefPtr<Gio::Menu> Shell::build_menu() {  // zone
    auto menu = Gio::Menu::create();
    m_edit_menu = Gio::Menu::create();   // filled by update_undo_ui
    menu->append_section(m_edit_menu);

    auto drives = Gio::Menu::create();
    drives->append("Read the drives again", "win.refresh");
    menu->append_section(drives);

    auto help = Gio::Menu::create();
    help->append("Keyboard Shortcuts", "win.shortcuts");
    help->append("Dump widget registry", "win.dump-registry");
    help->append("About Whip", "win.about");
    menu->append_section(help);

    auto quit = Gio::Menu::create();
    quit->append("Quit", "win.quit");
    menu->append_section(quit);
    return menu;
}

// Right-click menus. Items name actions in two groups the window carries:
// part.* (a drive or a slice of its map) and colour.* (a Colours row). Items
// whose action is disabled grey out, so the menu shows what is possible here.
// Partition JOBS (format, resize, delete...) land in this menu when they come,
// as undoable steps with a preview before anything touches a disk.
void Shell::build_popovers() {  // zone
    m_part_model = Gio::Menu::create();
    auto copy = Gio::Menu::create();
    copy->append("Copy device path", "part.copy::path");
    copy->append("Copy UUID", "part.copy::uuid");
    copy->append("Copy label", "part.copy::label");
    copy->append("Copy model", "part.copy::model");
    copy->append("Copy serial number", "part.copy::serial");
    m_part_model->append_section(copy);
    auto open = Gio::Menu::create();
    open->append("Open in Files", "part.open");
    m_part_model->append_section(open);
    m_part_menu.set_menu_model(m_part_model);
    m_part_menu.set_has_arrow(true);
    m_part_menu.set_parent(m_body);

    auto cm = Gio::Menu::create();
    auto c1 = Gio::Menu::create();
    c1->append("Reset to default", "colour.reset");
    cm->append_section(c1);
    auto c2 = Gio::Menu::create();
    c2->append("Copy colour", "colour.copy");
    c2->append("Paste colour", "colour.paste");
    cm->append_section(c2);
    m_colour_menu.set_menu_model(cm);
    m_colour_menu.set_has_arrow(true);
    m_colour_menu.set_parent(m_body);

    auto pm = Gio::Menu::create();
    auto p1 = Gio::Menu::create();
    p1->append("Copy this stick's report", "probe.copy");
    p1->append("Copy the whole probe", "probe.copy-all");
    pm->append_section(p1);
    auto p2 = Gio::Menu::create();
    p2->append("Show on the Drives page", "probe.drives");
    p2->append("Probe again", "probe.again");
    pm->append_section(p2);
    auto hm = Gio::Menu::create();
    auto h1 = Gio::Menu::create();
    h1->append("Copy this drive's health", "health.copy");
    h1->append("Copy every drive's health", "health.copy-all");
    hm->append_section(h1);
    auto h2 = Gio::Menu::create();
    h2->append("Read with smartctl\u2026", "health.smartctl");
    h2->append("Read all again", "health.again");
    h2->append("Show on the Drives page", "health.drives");
    hm->append_section(h2);
    m_health_menu.set_menu_model(hm);
    m_health_menu.set_has_arrow(true);
    m_health_menu.set_parent(m_body);

    m_fstab_model = Gio::Menu::create();   // filled per line by on_fstab_menu
    m_fstab_menu.set_menu_model(m_fstab_model);
    m_fstab_menu.set_has_arrow(true);
    m_fstab_menu.set_parent(m_body);

    m_probe_menu.set_menu_model(pm);
    m_probe_menu.set_has_arrow(true);
    m_probe_menu.set_parent(m_body);
}

}  // namespace whip
