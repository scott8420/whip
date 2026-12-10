#include "Shell.hpp"
#include "AboutWindow.hpp"
#include "Log.hpp"
#include "Look.hpp"
#include "Registry.hpp"
#include "ShortcutsDialog.hpp"
#include "model/Look.hpp"

#include <gdkmm/clipboard.h>
#include <giomm/appinfo.h>
#include <glibmm/convert.h>

// Shell_handlers.cpp -- HANDLERS: what a user action does.

namespace whip {

namespace {

std::string role_words(const std::string& id) {
    const model::Role* r = model::find_role(id);
    return r ? r->group + ", " + r->title : id;
}

}  // namespace

void Shell::on_refresh() {  // handler
    read_drives();
}

// Show a page and wear its colours: the window carries .page-<id> (the
// user's colours, model::theme_css) and .tint-<tint> (look.css's own, under
// it, for anything theme_css does not cover).
void Shell::on_nav(const std::string& id) {  // handler
    if (id.empty()) return;
    if (m_stack.get_visible_child_name() != Glib::ustring(id)) m_stack.set_visible_child(id);
    if (look::enabled()) {
        for (const auto& e : model::look::whip_nav()) {
            if (e.section) continue;
            remove_css_class("page-" + e.id);
            remove_css_class("tint-" + e.tint);
            if (e.id == id) {
                add_css_class("page-" + e.id);
                add_css_class("tint-" + e.tint);
            }
        }
        // Keep the sidebar's selection in step when the page came by key.
        for (auto* w = m_nav.get_first_child(); w; w = w->get_next_sibling())
            if (auto* row = dynamic_cast<Gtk::ListBoxRow*>(w); row && row->get_name() == Glib::ustring(id) &&
                                                               !row->is_selected())
                m_nav.select_row(*row);
    }
    m_page = id;
}

// ── the drive / partition menu ─────────────────────────────────────────────

// The menu is rebuilt for its target: only what this drive or slice has is
// offered (a partition with no UUID gets no "Copy UUID").
void Shell::on_drives_menu(DrivesPage::Target t, Gtk::Widget& at, double x, double y) {  // handler
    const model::Drive* d = m_drives.drive(t.drive);
    if (!d) return;
    m_menu_target = t;
    const model::Segment* s = m_drives.segment(t);
    const model::Volume* v = s ? s->vol : &d->dev;
    const model::Volume* in = model::innermost(v);

    m_part_model->remove_all();
    auto copy = Gio::Menu::create();
    if (v && !v->path.empty()) copy->append("Copy device path", "part.copy::path");
    if (in && !in->uuid.empty()) copy->append("Copy UUID", "part.copy::uuid");
    if (in && !in->label.empty()) copy->append("Copy label", "part.copy::label");
    if (!s && !d->model.empty()) copy->append("Copy model", "part.copy::model");
    if (!s && !d->serial.empty()) copy->append("Copy serial number", "part.copy::serial");
    if (copy->get_n_items() > 0) m_part_model->append_section(copy);
    if (v && !model::mount_point(*v).empty()) {
        auto open = Gio::Menu::create();
        open->append("Open in Files", "part.open");
        m_part_model->append_section(open);
    }
    if (m_part_model->get_n_items() == 0) {
        auto none = Gio::Menu::create();
        none->append("Nothing to do with free space yet", "part.none");
        m_part_model->append_section(none);
    }
    popup(m_part_menu, at, x, y);
}

void Shell::on_part_copy(const std::string& what) {  // handler
    const model::Drive* d = m_drives.drive(m_menu_target.drive);
    if (!d) return;
    const model::Segment* s = m_drives.segment(m_menu_target);
    const model::Volume* v = s ? s->vol : &d->dev;
    const model::Volume* in = model::innermost(v);
    std::string text;
    if (what == "path" && v)        text = v->path;
    else if (what == "uuid" && in)  text = in->uuid;
    else if (what == "label" && in) text = in->label;
    else if (what == "model")       text = d->model;
    else if (what == "serial")      text = d->serial;
    if (!text.empty()) copy_text(text);
}

void Shell::on_part_open() {  // handler
    const model::Drive* d = m_drives.drive(m_menu_target.drive);
    if (!d) return;
    const model::Segment* s = m_drives.segment(m_menu_target);
    const model::Volume* v = s ? s->vol : &d->dev;
    const std::string m = v ? model::mount_point(*v) : std::string{};
    if (m.empty()) return;
    try {
        Gio::AppInfo::launch_default_for_uri(Glib::filename_to_uri(m));
        if (auto lg = log::get(log::Area::Shell)) lg->info("opened {} in Files", m);
    } catch (const Glib::Error& e) {
        if (auto lg = log::get(log::Area::Shell)) lg->warn("couldn't open {}: {}", m, e.what());
    }
}

// ── colours: every change is one step through the journal ──────────────────

void Shell::on_colour_menu(const std::string& id, Gtk::Widget& at, double x, double y) {  // handler
    m_colour_target = id;
    if (auto a = std::dynamic_pointer_cast<Gio::SimpleAction>(m_colour_actions->lookup_action("reset")))
        a->set_enabled(!m_theme.is_default(id));
    popup(m_colour_menu, at, x, y);
}

void Shell::on_colour_pick(const std::string& id, model::Rgb c) {  // handler
    const bool kept = m_journal.run("Change " + role_words(id), {id},
                                    [&] { m_theme.put(id, c); });
    if (auto lg = log::get(log::Area::Theme))
        lg->info("{} -> {}{}", id, model::to_hex(c), kept ? "" : " (no change)");
    apply_theme();
    save_theme();
}

void Shell::on_colour_reset() {  // handler
    const std::string id = m_colour_target;
    if (id.empty() || m_theme.is_default(id)) return;
    m_journal.run("Reset " + role_words(id), {id}, [&] { m_theme.put(id, std::nullopt); });
    apply_theme();
    save_theme();
}

void Shell::on_colour_copy() {  // handler
    if (!m_colour_target.empty()) copy_text(model::to_hex(m_theme.colour(m_colour_target)));
}

// A hex from the clipboard ("#38bdf8", "38bdf8", "#abc"); anything else is
// logged and ignored.
void Shell::on_colour_paste() {  // handler
    const std::string id = m_colour_target;
    if (id.empty()) return;
    auto clip = get_clipboard();
    clip->read_text_async([this, id, clip](const Glib::RefPtr<Gio::AsyncResult>& r) {
        Glib::ustring text;
        try { text = clip->read_text_finish(r); } catch (const Glib::Error&) { return; }
        std::string t = text;
        while (!t.empty() && std::isspace(static_cast<unsigned char>(t.back()))) t.pop_back();
        while (!t.empty() && std::isspace(static_cast<unsigned char>(t.front()))) t.erase(0, 1);
        if (auto c = model::parse_hex(t)) {
            on_colour_pick(id, *c);
        } else if (auto lg = log::get(log::Area::Theme)) {
            lg->info("paste: \"{}\" is not a colour", t.substr(0, 40));
        }
    });
}

void Shell::on_colours_reset_all() {  // handler
    const auto ids = m_theme.changed();
    if (ids.empty()) return;
    m_journal.run("Reset all colours", ids, [&] {
        for (const auto& id : ids) m_theme.put(id, std::nullopt);
    });
    apply_theme();
    save_theme();
}

void Shell::on_undo() {  // handler
    const auto r = m_journal.undo();
    if (!r.done) return;
    if (auto lg = log::get(log::Area::Shell)) lg->info("undid: {}", r.label);
    apply_theme();
    save_theme();
}

void Shell::on_redo() {  // handler
    const auto r = m_journal.redo();
    if (!r.done) return;
    if (auto lg = log::get(log::Area::Shell)) lg->info("redid: {}", r.label);
    apply_theme();
    save_theme();
}

void Shell::on_dump_registry() {  // handler
    registry::dump();
}

void Shell::on_about() {  // handler
    if (!m_about) m_about = std::make_unique<AboutWindow>(*this);
    m_about->present();
}

void Shell::on_shortcuts() {  // handler
    if (!m_shortcuts) m_shortcuts = std::make_unique<ShortcutsDialog>();
    m_shortcuts->show(*this);
}

}  // namespace whip
