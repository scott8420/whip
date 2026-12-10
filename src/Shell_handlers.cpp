#include "Shell.hpp"
#include "AboutWindow.hpp"
#include "Log.hpp"
#include "Look.hpp"
#include "Registry.hpp"
#include "ShortcutsDialog.hpp"
#include "FormatDialog.hpp"
#include "UDisks.hpp"
#include "Lsblk.hpp"
#include "model/Format.hpp"
#include "model/Look.hpp"
#include "model/Busy.hpp"
#include "model/Probe.hpp"

#include <gdkmm/clipboard.h>
#include <gtkmm/alertdialog.h>
#include <giomm/appinfo.h>
#include <glibmm/convert.h>
#include <glibmm/main.h>

#include <cstdlib>
#include <atomic>
#include <fstream>
#include <sstream>
#include <thread>

#include <glibmm/main.h>
#include <glibmm/miscutils.h>
#include <glibmm/spawn.h>
#include <sys/wait.h>
#include "model/Smart.hpp"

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
    if (m_page == "probe") on_probe();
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
    // The probe looks again by itself while it shows (a stick that never
    // becomes a drive sends UDisks2 nothing, so there is no signal to wait for).
    if (id == "probe" && m_page != "probe") {
        on_probe();
        m_probe_timer = Glib::signal_timeout().connect([this] { probe_tick(); return true; }, 2000);
    } else if (id != "probe") {
        m_probe_timer.disconnect();
    }
    m_page = id;
    update_undo_ui();   // Undo names what it would undo on THIS page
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
        open->append("Show what fills it", "part.usage");
        m_part_model->append_section(open);
    }
    // s008: start-up mounts, for anything that can have one.
    if (s && in && model::cannot_add(*in, *d).empty()) {
        auto st = Gio::Menu::create();
        st->append(fstab_entry_for(*in) ? "Change its start-up mount\u2026" : "Mount at start-up\u2026", "part.fstab");
        m_part_model->append_section(st);
    }
    // Mount / unmount: removable drives only (the same rule as formatting --
    // unmounting /boot from here helps nobody).
    if (s && model::refuse(*d, m_drives.show_loops()).empty())
        if (const model::Volume* fsv = model::mountable(s->vol)) {
            auto mnt = Gio::Menu::create();
            if (fsv->mounts.empty()) mnt->append("Mount", "part.mount");
            else {
                mnt->append("Unmount", "part.unmount");
                mnt->append("Force unmount\u2026", "part.force-unmount");
            }
            m_part_model->append_section(mnt);
        }
    if (!s) {
        auto fold = Gio::Menu::create();
        fold->append(m_drives.folded(t.drive) ? "Unfold" : "Fold to one line", "part.fold");
        fold->append("Fold all drives", "part.fold-all");
        fold->append("Unfold all drives", "part.unfold-all");
        m_part_model->append_section(fold);
    }
    // One partition at a time (s004): delete one, or make one in free space.
    if (s) {
        auto ed = Gio::Menu::create();
        if (model::delete_refuse(*d, *s, m_drives.show_loops()).empty())
            ed->append("Delete partition\u2026", "part.delete");
        if (s->kind == model::SegKind::Free && model::new_part_refuse(*d, *s, m_drives.show_loops()).empty())
            ed->append("New partition here\u2026", "part.new");
        if (ed->get_n_items() > 0) m_part_model->append_section(ed);
    }
    if (model::refuse(*d, m_drives.show_loops()).empty()) {
        auto fmt = Gio::Menu::create();
        fmt->append("Format or split drive\u2026", "part.format");
        if (!s) fmt->append("Write an ISO to this drive\u2026", "part.iso");
        m_part_model->append_section(fmt);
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

void Shell::on_drives_action(const std::string& a, DrivesPage::Target t) {  // handler
    m_menu_target = t;
    if (a == "format")         on_format(t.drive);
    else if (a == "open")      on_part_open();
    else if (a == "copy-uuid") on_part_copy("uuid");
    else if (a == "copy-path") on_part_copy("path");
    else if (a == "mount")     on_mount();
    else if (a == "unmount")   on_unmount(false);
    else if (a == "force-unmount") on_unmount(true);
    else if (a == "delete")    on_delete_part();
    else if (a == "new")       on_new_part();
    else if (a == "iso")       on_write_iso(t.drive);
    else if (a == "health")    on_nav("health");
    else if (a == "usage")     on_usage();
    else if (a == "fstab")     on_fstab_for_volume();
}

// s007: the Usage page on the menu's mounted partition.
void Shell::on_usage() {  // handler
    const model::Drive* d = m_drives.drive(m_menu_target.drive);
    if (!d) return;
    const model::Segment* s = m_drives.segment(m_menu_target);
    const model::Volume* v = s ? s->vol : &d->dev;
    const std::string m = v ? model::mount_point(*v) : std::string{};
    if (m.empty()) return;
    m_usage.show_mount(m);
    on_nav("usage");
}

// s005: the Write ISO page with this drive chosen.
void Shell::on_write_iso(int drive) {  // handler
    const model::Drive* d = m_drives.drive(drive);
    if (!d) return;
    m_iso.preselect(d->dev.path);
    on_nav("iso");
}

// ── one partition at a time (s004) ─────────────────────────────────────────

void Shell::on_delete_part() {  // handler
    const model::Drive* d = m_drives.drive(m_menu_target.drive);
    const model::Segment* s = m_drives.segment(m_menu_target);
    if (!d || !s || !model::delete_refuse(*d, *s, m_drives.show_loops()).empty()) return;
    const std::string name = s->vol->name;
    const std::string drive_path = d->dev.path;
    auto a = Gtk::AlertDialog::create("Delete " + name + "?");
    a->set_detail("This erases " + model::erase_line(*s->vol) + ".\n\nThe space becomes free; the other "
                  "partitions stay as they are. It can't be undone: the files on it are gone.");
    a->set_buttons({"Cancel", "Delete"});
    a->set_cancel_button(0);
    a->set_default_button(0);
    a->choose(*this, [this, a, name, drive_path](Glib::RefPtr<Gio::AsyncResult>& r) {
        try { if (a->choose_finish(r) != 1) return; } catch (const Glib::Error&) { return; }
        // What is mounted on it NOW (the desktop may have mounted it since).
        std::vector<std::string> mounted;
        std::string error;
        auto fresh = model::parse_lsblk(run_lsblk(drive_path, error), &error);
        for (const auto& fd : fresh) {
            std::function<void(const model::Volume&, bool)> walk = [&](const model::Volume& v, bool in) {
                const bool here = in || v.name == name;
                for (const auto& c : v.children) walk(c, here);
                if (here && !v.mounts.empty()) mounted.push_back(v.name);
            };
            walk(fd.dev, false);
        }
        if (!m_udisks) m_udisks = std::make_unique<UDisks>();
        m_udisks->delete_partition(name, mounted, [this, name, n = mounted.size()](std::string err, int failed) {
            if (!err.empty()) {
                if (failed >= 0 && std::size_t(failed) < n) unmount_failed(name, err);
                else {
                    auto b = Gtk::AlertDialog::create("Couldn't delete " + name);
                    b->set_detail(err);
                    b->show(*this);
                }
            }
            queue_read_drives();
        });
    });
}

void Shell::on_new_part() {  // handler
    const model::Drive* d = m_drives.drive(m_menu_target.drive);
    const model::Segment* s = m_drives.segment(m_menu_target);
    if (!d || !s || !model::new_part_refuse(*d, *s, m_drives.show_loops()).empty()) return;
    m_newpart = std::make_unique<NewPartDialog>(*this, m_theme, *d, *s);
    m_newpart->signal_create().connect([this, name = d->dev.name, table = d->pttype](model::PlannedPart pp) {
        if (!m_udisks) m_udisks = std::make_unique<UDisks>();
        m_udisks->create_partition(name, table, pp, [this](std::string err, int) {
            if (!err.empty()) {
                auto b = Gtk::AlertDialog::create("Couldn't make the partition");
                b->set_detail(err);
                b->show(*this);
            }
            queue_read_drives();
        });
    });
    m_newpart->present();
}

// ── mount / unmount (s003c) ────────────────────────────────────────────────

void Shell::on_mount() {  // handler
    const model::Drive* d = m_drives.drive(m_menu_target.drive);
    const model::Segment* s = m_drives.segment(m_menu_target);
    if (!d || !s || !model::refuse(*d, m_drives.show_loops()).empty()) return;
    const model::Volume* v = model::mountable(s->vol);
    if (!v || !v->mounts.empty()) return;
    if (!m_udisks) m_udisks = std::make_unique<UDisks>();
    m_udisks->mount(v->name, [this, name = v->name](std::string error, std::string where) {
        if (!error.empty()) {
            auto a = Gtk::AlertDialog::create("Couldn't mount " + name);
            a->set_detail(error);
            a->show(*this);
        }
        queue_read_drives();
    });
}

void Shell::on_unmount(bool force) {  // handler
    const model::Drive* d = m_drives.drive(m_menu_target.drive);
    const model::Segment* s = m_drives.segment(m_menu_target);
    if (!d || !s || !model::refuse(*d, m_drives.show_loops()).empty()) return;
    const model::Volume* v = model::mountable(s->vol);
    if (!v || v->mounts.empty()) return;
    if (!m_udisks) m_udisks = std::make_unique<UDisks>();
    const std::string name = v->name;
    auto go = [this, name, force] {
        m_udisks->unmount(name, force, [this, name](std::string error, int) {
            if (!error.empty()) unmount_failed(name, error);
            queue_read_drives();
        });
    };
    if (!force) { go(); return; }
    // Force: say what it costs first, every time.
    auto a = Gtk::AlertDialog::create("Force unmount " + name + "?");
    a->set_detail(model::force_unmount_warning());
    a->set_buttons({"Cancel", "Force unmount"});
    a->set_cancel_button(0);
    a->set_default_button(0);
    a->choose(*this, [a, go](Glib::RefPtr<Gio::AsyncResult>& r) {
        try { if (a->choose_finish(r) == 1) go(); } catch (const Glib::Error&) {}
    });
}

// Linux said busy (or no): name who holds it, offer Force.
void Shell::unmount_failed(const std::string& name, const std::string& error) {  // handler
    std::vector<std::string> mounts, devs;
    for (int i = 0; const model::Drive* d = m_drives.drive(i); ++i) {
        std::function<void(const model::Volume&)> walk = [&](const model::Volume& v) {
            if (v.name == name) {
                mounts = model::mount_points_under(v);
                devs = model::device_paths_under(v);
            }
            for (const auto& c : v.children) walk(c);
        };
        walk(d->dev);
    }
    const auto busy = model::find_holders(mounts, devs);
    if (auto lg = log::get(log::Area::Io))
        for (const auto& h : busy.holders) lg->info("busy: {} ({}) {}", h.name, h.pid, h.how);
    auto a = Gtk::AlertDialog::create("Couldn't unmount " + name);
    a->set_detail(error + "\n\n" + model::busy_words(busy) + "\n\nForce unmount: " +
                  model::force_unmount_warning());
    a->set_buttons({"Close", "Force unmount"});
    a->set_cancel_button(0);
    a->set_default_button(0);
    a->choose(*this, [this, a, name](Glib::RefPtr<Gio::AsyncResult>& r) {
        try {
            if (a->choose_finish(r) != 1) return;
        } catch (const Glib::Error&) { return; }
        m_udisks->unmount(name, true, [this, name](std::string error, int) {
            if (!error.empty()) {
                auto b = Gtk::AlertDialog::create("Couldn't force unmount " + name);
                b->set_detail(error);
                b->show(*this);
            }
            queue_read_drives();
        });
    });
}

// The dialog checks nothing the model hasn't: refuse() is asked again here,
// so a menu or button that slipped through still can't open it.
void Shell::on_format(int index) {  // handler
    const model::Drive* d = m_drives.drive(index);
    if (!d) return;
    if (auto why = model::refuse(*d, m_drives.show_loops()); !why.empty()) {
        if (auto lg = log::get(log::Area::Shell)) lg->warn("format {} refused: {}", d->dev.path, why);
        return;
    }
    if (!m_udisks) m_udisks = std::make_unique<UDisks>();
    m_format = std::make_unique<FormatDialog>(*this, m_theme, *m_udisks, *d);
    // The watch re-reads as UDisks2 reports the new table; this is the
    // belt to its braces (no UDisks2 signals -> still a fresh map).
    m_format->signal_done().connect([this] { queue_read_drives(); });
    m_format->present();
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
    // On the Start-up page Ctrl+Z undoes a line of the draft; elsewhere a colour.
    if (m_page == "fstab") {
        const auto r = m_fstab_journal.undo();
        if (r.done) if (auto lg = log::get(log::Area::Shell)) lg->info("undid: {}", r.label);
        return;
    }
    const auto r = m_journal.undo();
    if (!r.done) return;
    if (auto lg = log::get(log::Area::Shell)) lg->info("undid: {}", r.label);
    apply_theme();
    save_theme();
}

void Shell::on_redo() {  // handler
    if (m_page == "fstab") {
        const auto r = m_fstab_journal.redo();
        if (r.done) if (auto lg = log::get(log::Area::Shell)) lg->info("redid: {}", r.label);
        return;
    }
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

// ── the USB probe ──────────────────────────────────────────────────────────

void Shell::on_probe() {  // handler
    const char* root = std::getenv("WHIP_SYS_ROOT");   // a fake sysfs, for testing
    auto found = model::probe_usb(root && *root ? root : "/sys");
    std::string note;
    std::string log = read_kernel_log(note);
    m_probe_sig = model::probe_signature(found);
    if (auto lg = log::get(log::Area::Drives)) {
        lg->info("probe: {} USB storage device(s){}", found.size(), note.empty() ? "" : " -- " + note);
        for (const auto& u : found)
            lg->info("probe: {} {} -> {}", u.port, model::usb_title(u), model::verdict(u).headline);
    }
    const std::string sys = root && *root ? root : "/sys";
    std::string hint = model::error_hint(model::usb_errors(log), found,
                                         [&](const std::string& bus) { return model::usb_controller(sys, bus); });
    if (auto lg = log::get(log::Area::Drives); lg && !hint.empty()) lg->info("probe: {}", hint);
    // What is on each stick comes from the Drives reading (lsblk), not sysfs.
    model::FormatMap formats;
    for (int i = 0; const model::Drive* d = m_drives.drive(i); ++i)
        formats.emplace_back(d->dev.name, model::format_lines(*d));
    m_probe.show(std::move(found), std::move(log), std::move(note), std::move(hint), std::move(formats));
}

void Shell::on_probe_menu(int i, Gtk::Widget& at, double x, double y) {  // handler
    if (i < 0 || i >= int(m_probe.found().size())) return;
    m_probe_target = i;
    const bool works = model::verdict(m_probe.found()[std::size_t(i)]).health == model::Health::Works;
    if (auto a = std::dynamic_pointer_cast<Gio::SimpleAction>(m_probe_actions->lookup_action("drives")))
        a->set_enabled(works);
    popup(m_probe_menu, at, x, y);
}

void Shell::on_probe_copy(int i) {  // handler
    const auto& all = m_probe.found();
    if (i >= 0 && i < int(all.size()))
        copy_text(model::probe_report_one(all[std::size_t(i)], m_probe.log(), m_probe.formats()));
    else copy_text(model::probe_report(all, m_probe.log(), m_probe.log_note(), m_probe.formats()) +
                   (m_probe.hint().empty() ? "" : "    Where: " + m_probe.hint() + "\n"));
}

}  // namespace whip

namespace whip {

// ── health (s006) ──────────────────────────────────────────────────────────

// Every drive on the Health page, read again. UDisks2 needs no password.
// WHIP_SMART_DIR=<folder>: read <folder>/<name>.json (smartctl -j output)
// instead -- tests/fixtures, or a dump Scott sends from his Mac.
void Shell::on_health() {  // handler
    const char* dir = std::getenv("WHIP_SMART_DIR");
    for (const auto& d : m_health.drives()) {
        const std::string path = d.dev.path;
        if (dir && *dir) {
            const std::string f = std::string(dir) + "/" + d.dev.name + ".json";
            std::ifstream in(f);
            model::SmartData s;
            if (in) {
                std::stringstream ss;
                ss << in.rdbuf();
                s = model::parse_smartctl_json(ss.str());
            } else {
                s.source = "smartctl";
                s.why_none = "no file " + f;
            }
            health_arrived(path, std::move(s));
            continue;
        }
        if (auto why = model::smart_none_reason(d); !why.empty()) {
            model::SmartData s;
            s.source = "Whip";
            health_arrived(path, std::move(s));
            continue;
        }
        if (!m_udisks) m_udisks = std::make_unique<UDisks>();
        m_udisks->read_health(d.dev.name, [this, path](model::SmartData s) { health_arrived(path, std::move(s)); });
    }
}

// smartctl knows more drives (and USB cases) than UDisks2, but needs root:
// pkexec asks for the password. Run on a worker; the main loop polls.
void Shell::on_smartctl(const std::string& path) {  // handler
    if (path.empty()) return;
    const std::string prog = Glib::find_program_in_path("smartctl");
    if (prog.empty()) {
        model::SmartData s;
        s.source = "smartctl";
        s.why_none = "smartctl isn't installed. Install it with: sudo dnf install smartmontools";
        health_arrived(path, std::move(s));
        return;
    }
    if (Glib::find_program_in_path("pkexec").empty()) {
        model::SmartData s;
        s.source = "smartctl";
        s.why_none = "pkexec (polkit), which asks for the password, isn't installed.";
        health_arrived(path, std::move(s));
        return;
    }
    struct Run {
        std::atomic<bool> done{false};
        std::string out, err;
        int status = 0;
    };
    auto run = std::make_shared<Run>();
    m_health.set_busy(path, "Asking smartctl (it asks for your password)…");
    if (auto lg = log::get(log::Area::Io)) lg->info("health: pkexec smartctl -j -x {}", path);
    std::thread([run, prog, path] {
        try {
            Glib::spawn_sync("", std::vector<std::string>{"pkexec", prog, "-j", "-x", path},
                             Glib::SpawnFlags::SEARCH_PATH, {}, &run->out, &run->err, &run->status);
        } catch (const Glib::Error& e) {
            run->err = e.what();
            run->status = -1;
        }
        run->done = true;
    }).detach();
    Glib::signal_timeout().connect([this, run, path] {
        if (!run->done) return true;
        m_health.set_busy(path, "");
        model::SmartData s = model::parse_smartctl_json(run->out);
        const int code = WIFEXITED(run->status) ? WEXITSTATUS(run->status) : -1;
        if (!s.available && run->out.empty()) {
            // pkexec: 126 = the password dialog was dismissed, 127 = not allowed.
            s.why_none = code == 126   ? "Cancelled: no password given."
                         : code == 127 ? "Not allowed: the password couldn't be asked for or was refused. " + run->err
                         : (run->err.empty() ? "smartctl didn't answer." : run->err);
        }
        if (auto lg = log::get(log::Area::Io))
            lg->info("health: smartctl {} exit {} available={} {}", path, code, s.available, s.why_none);
        health_arrived(path, std::move(s));
        return false;
    }, 200);
}

void Shell::on_health_menu(const std::string& path, Gtk::Widget& at, double x, double y) {  // handler
    m_health_target = path;
    popup(m_health_menu, at, x, y);
}

}  // namespace whip
