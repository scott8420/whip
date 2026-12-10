#include "Shell.hpp"
#include "FstabDialog.hpp"
#include "Log.hpp"
#include "UDisks.hpp"
#include "model/Help.hpp"

#include <gtkmm/alertdialog.h>
#include <giomm/appinfo.h>
#include <glibmm/convert.h>
#include <glibmm/fileutils.h>
#include <glibmm/miscutils.h>
#include <glibmm/spawn.h>

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <set>

#include <unistd.h>

// Shell_fstab.cpp -- START-UP (s008): the fstab page. Every edit is a step in
// m_fstab_journal over m_fstab_draft; Save is the only thing that writes, and
// it writes through UDisks (UDisks::fstab_apply).

namespace whip {

namespace {

std::string fstab_path() {
    if (const char* f = std::getenv("WHIP_FSTAB_FILE"); f && *f) return f;
    return "/etc/fstab";
}

std::string backup_dir() {
    return Glib::build_filename(Glib::get_user_config_dir(), "whip", "fstab-backups");
}

std::string stamp() {
    char buf[32];
    const std::time_t t = std::time(nullptr);
    std::strftime(buf, sizeof buf, "%Y-%m-%d-%H%M%S", std::localtime(&t));
    return buf;
}

// "~/.config/..." reads better than "/home/scott/.config/...".
std::string tilde(const std::string& p) {
    const std::string home = Glib::get_home_dir();
    if (!home.empty() && p.rfind(home + "/", 0) == 0) return "~" + p.substr(home.size());
    return p;
}

// Walk a drive's volumes, innermost included (LUKS -> its filesystem).
void each_volume(const model::Volume& v, const std::function<void(const model::Volume&)>& f) {
    f(v);
    for (const auto& c : v.children) each_volume(c, f);
}

}  // namespace

void Shell::on_fstab_read(bool fresh) {  // start-up
    const std::string path = fstab_path();
    m_fstab_fixture = path == "/etc/fstab" ? std::string{} : path;
    std::string text;
    m_fstab_error.clear();
    try {
        text = Glib::file_get_contents(path);
    } catch (const Glib::Error& e) {
        m_fstab_error = "Couldn't read " + path + ": " + std::string(e.what());
    }
    auto f = model::parse_fstab(text);
    if (auto lg = log::get(log::Area::Io)) {
        if (m_fstab_error.empty()) lg->info("fstab: {} line(s), {} entr(ies) from {}", f.lines.size(), f.entries.size(), path);
        else lg->error("{}", m_fstab_error);
        for (int n : f.bad_lines) lg->warn("fstab: line {} isn't an entry: {}", n, f.lines[std::size_t(n - 1)]);
    }
    if (fresh || !m_fstab_read) {
        m_fstab_draft.load(std::move(f));
        m_fstab_journal.clear();
    } else {
        m_fstab_draft.reload(std::move(f));
    }
    m_fstab_read = true;
    fstab_show();
}

std::vector<std::string> Shell::fstab_mounted() const {  // start-up
    std::set<std::string> dirs;
    try {
        for (const auto& e : model::parse_fstab(Glib::file_get_contents("/proc/self/mounts")).entries)
            dirs.insert(e.dir);
    } catch (const Glib::Error&) {}
    for (const auto& d : m_all_drives)   // a fixture's drives carry their own mounts
        each_volume(d.dev, [&](const model::Volume& v) { for (const auto& m : v.mounts) dirs.insert(m); });
    return {dirs.begin(), dirs.end()};
}

void Shell::fstab_show() {  // start-up
    m_fstab.show(m_fstab_draft, m_all_drives, fstab_mounted(), m_fstab_error, m_fstab_fixture);
}

int Shell::fstab_entry_for(const model::Volume& v) const {  // start-up
    for (const auto& [id, e] : m_fstab_draft.entries()) {
        const auto w = model::find_volume(e.spec, m_all_drives);
        if (w.vol && w.vol->path == v.path && !v.path.empty()) return id;
    }
    return 0;
}

void Shell::on_fstab_add(const model::Volume* pick) {  // start-up
    std::vector<FstabDialog::Choice> choices;
    std::vector<std::string> taken;
    for (const auto& [id, e] : m_fstab_draft.entries()) taken.push_back(e.dir);
    int at = -1;
    for (const auto& d : m_all_drives) {
        if (!model::shown(d, m_drives.show_loops()) || model::is_apple_helper(d)) continue;
        each_volume(d.dev, [&](const model::Volume& v) {
            if (!model::cannot_add(v, d).empty() || fstab_entry_for(v) != 0) return;
            FstabDialog::Choice c;
            c.title = model::drive_title(d) + " (" + v.name + ")  ·  " + v.fstype +
                      (v.label.empty() ? "" : "  ·  “" + v.label + "”") + "  ·  " + model::human_size(v.size);
            c.entry = model::suggest_entry(v, d, unsigned(getuid()), unsigned(getgid()), taken);
            if (pick && pick->path == v.path) at = int(choices.size());
            choices.push_back(std::move(c));
        });
    }
    if (choices.empty()) {
        auto a = Gtk::AlertDialog::create("No drive to add");
        a->set_detail("Every drive that can be mounted already has a start-up line, or none is plugged in. "
                       "(The Mac's own drive, encrypted drives that are locked, swap and Apple's formats "
                       "can't be added.)");
        a->show(*this);
        return;
    }
    m_fstab_edit = std::make_unique<FstabDialog>(*this, m_all_drives, m_fstab_draft.others(0), std::nullopt,
                                                 std::move(choices), at < 0 ? 0 : at);
    m_fstab_edit->signal_keep().connect([this](model::FstabEntry e) {
        const int id = m_fstab_draft.next_id();
        e.order = m_fstab_draft.end_order();
        m_fstab_journal.run("Add " + e.dir, {id}, [&] { m_fstab_draft.put(id, e); });
    });
    m_fstab_edit->present();
}

void Shell::on_fstab_change(int id) {  // start-up
    const auto was = m_fstab_draft.get(id);
    if (!was || was->fields < 6) return;
    m_fstab_edit = std::make_unique<FstabDialog>(*this, m_all_drives, m_fstab_draft.others(id), was,
                                                 std::vector<FstabDialog::Choice>{}, 0);
    m_fstab_edit->signal_keep().connect([this, id](model::FstabEntry e) {
        m_fstab_journal.run("Change " + (e.type == "swap" ? std::string("swap") : e.dir), {id},
                            [&] { m_fstab_draft.put(id, e); });
    });
    m_fstab_edit->present();
}

void Shell::on_fstab_remove(int id) {  // start-up
    const auto e = m_fstab_draft.get(id);
    if (!e) return;
    const auto w = model::describe(*e, m_all_drives, {});
    if (w.system) {
        auto a = Gtk::AlertDialog::create("Whip won't remove " + (e->type == "swap" ? std::string("swap") : e->dir));
        a->set_detail("The computer needs this line to start. Change it instead if something about it is wrong.");
        a->show(*this);
        return;
    }
    if (w.locked) return;
    // No question: it is only the draft, and Ctrl+Z brings it back.
    m_fstab_journal.run("Remove " + e->dir, {id}, [&] { m_fstab_draft.put(id, std::nullopt); });
}

void Shell::on_fstab_restore(int id) {  // start-up
    const auto b = m_fstab_draft.base_entry(id);
    if (!b || m_fstab_draft.get(id)) return;
    m_fstab_journal.run("Bring back " + b->dir, {id}, [&] { m_fstab_draft.put(id, b); });
}

void Shell::on_fstab_discard() {  // start-up
    std::set<int> ids;
    for (const auto& [id, e] : m_fstab_draft.entries()) ids.insert(id);
    for (const auto& [id, e] : m_fstab_draft.removed()) ids.insert(id);
    const std::vector<int> all(ids.begin(), ids.end());
    m_fstab_journal.run("Discard changes", all, [&] {
        for (int id : all) m_fstab_draft.put(id, m_fstab_draft.base_entry(id));
    });
}

void Shell::on_fstab_save() {  // start-up
    const auto changes = m_fstab_draft.changes();
    if (changes.empty() || !m_fstab_fixture.empty() || !m_fstab_error.empty()) return;

    // findmnt checks the file as it will be (util-linux; no password).
    std::vector<std::string> checks;
    bool checked = false;
    const std::string tmp = Glib::build_filename(Glib::get_tmp_dir(), "whip-fstab-" + std::to_string(getpid()));
    try {
        Glib::file_set_contents(tmp, m_fstab_draft.preview());
        std::string out, err;
        int status = 0;
        Glib::spawn_sync("", std::vector<std::string>{"findmnt", "--verify", "--verbose", "--tab-file", tmp},
                         Glib::SpawnFlags::SEARCH_PATH, {}, &out, &err, &status);
        // Only what concerns the lines being saved; the rest was there before.
        std::set<std::string> dirs;
        for (const auto& c : changes)
            if (c.after) dirs.insert(c.after->type == "swap" ? c.after->spec : c.after->dir);
        int other = 0;
        for (auto& w : model::findmnt_words(out)) {
            const auto colon = w.find(": ");
            if (colon != std::string::npos && dirs.count(w.substr(0, colon))) checks.push_back(std::move(w));
            else ++other;
        }
        if (other > 0)
            checks.push_back(std::to_string(other) + (other == 1 ? " more remark" : " more remarks") +
                             " about lines you didn't change (findmnt --verify shows them all).");
        checked = true;
    } catch (const Glib::Error& e) {
        if (auto lg = log::get(log::Area::Io)) lg->warn("findmnt --verify: {}", e.what());
    }
    std::filesystem::remove(tmp);

    const std::string backup = Glib::build_filename(backup_dir(), "fstab-" + stamp());
    m_fstab_save = std::make_unique<FstabSaveDialog>(*this, changes, checks, checked, tilde(backup));
    m_fstab_save->signal_save().connect([this, changes, backup] {
        // The copy first: if it can't be made, nothing is written.
        try {
            std::filesystem::create_directories(backup_dir());
            Glib::file_set_contents(backup, Glib::file_get_contents("/etc/fstab"));
        } catch (const Glib::Error& e) {   // (Glib::Error is a std::exception: catch it first)
            m_fstab.set_note("Nothing saved: couldn't keep a copy of the old file (" + std::string(e.what()) + ").", "stop");
            return;
        } catch (const std::exception& e) {
            m_fstab.set_note("Nothing saved: couldn't keep a copy of the old file (" + std::string(e.what()) + ").", "stop");
            return;
        }
        // Each change is made on its own drive's block when it is plugged in,
        // else on any drive (UDisks finds the line by its fields).
        std::string any;
        for (const auto& d : m_all_drives)
            if (d.dev.type == "disk" && !d.dev.name.empty()) { any = d.dev.name; break; }
        std::vector<std::string> blocks;
        for (const auto& c : changes) {
            const auto w = model::find_volume((c.after ? *c.after : *c.before).spec, m_all_drives);
            blocks.push_back(w.drive >= 0 ? m_all_drives[std::size_t(w.drive)].dev.name : any);
        }
        if (!m_udisks) m_udisks = std::make_unique<UDisks>();
        m_fstab.set_busy(true);
        m_fstab.set_note("Saving… (UDisks may ask for your password)", "");
        const std::size_t n = changes.size();
        m_udisks->fstab_apply(changes, blocks, [](int) {},
            [this, n, backup](std::string error, int failed) {
                m_fstab.set_busy(false);
                on_fstab_read(false);   // what the file says now; the draft keeps what wasn't saved
                if (error.empty()) {
                    m_fstab.set_note("Saved. It takes effect the next time the computer starts (Mount now on a "
                                     "line mounts it today). The old file is in " + tilde(backup) + ".", "ok");
                } else if (failed <= 0) {
                    m_fstab.set_note("Nothing was saved. UDisks said: " + error, "stop");
                } else {
                    m_fstab.set_note("Saved " + std::to_string(failed) + " of " + std::to_string(n) +
                                     " changes, then UDisks said: " + error + "  The rest are still here, not saved.",
                                     "stop");
                }
            });
    });
    m_fstab_save->present();
}

void Shell::on_fstab_mount(int id) {  // start-up
    const auto e = m_fstab_draft.get(id);
    if (!e) return;
    const auto w = model::find_volume(e->spec, m_all_drives);
    if (!w.vol) return;
    if (!m_udisks) m_udisks = std::make_unique<UDisks>();
    // Mount now uses the SAVED line: UDisks reads /etc/fstab for it. The
    // folder must exist (systemd makes it at start-up; mount(8) doesn't).
    m_udisks->mount(w.vol->name, [this, dir = e->dir](std::string error, std::string where) {
        if (!error.empty()) m_fstab.set_note("Couldn't mount " + dir + ": " + error, "stop");
        else m_fstab.set_note("Mounted at " + where + ".", "ok");
        queue_read_drives();
    });
}

void Shell::on_fstab_menu(int id, Gtk::Widget& at, double x, double y) {  // start-up
    m_fstab_target = id;
    const auto e = m_fstab_draft.get(id);
    const auto base = m_fstab_draft.base_entry(id);
    m_fstab_model->remove_all();
    if (!e) {   // a removed line, not saved yet
        auto s = Gio::Menu::create();
        s->append("Bring it back", "fstab.restore");
        m_fstab_model->append_section(s);
        auto c = Gio::Menu::create();
        c->append("Copy this line", "fstab.copy");
        m_fstab_model->append_section(c);
        popup(m_fstab_menu, at, x, y);
        return;
    }
    const auto mounted = fstab_mounted();
    const auto w = model::describe(*e, m_all_drives, mounted);
    const auto where = model::find_volume(e->spec, m_all_drives);
    const bool is_mounted = std::find(mounted.begin(), mounted.end(), e->dir) != mounted.end();

    auto ed = Gio::Menu::create();
    if (!w.locked) ed->append("Change…", "fstab.change");
    if (!w.locked && !w.system) ed->append("Remove", "fstab.remove");
    if (ed->get_n_items() > 0) m_fstab_model->append_section(ed);

    auto use = Gio::Menu::create();
    const bool saved = base && model::same_line(*base, *e);
    if (where.vol && !is_mounted && e->type != "swap") use->append(saved ? "Mount now" : "Mount now (save first)", "fstab.mount");
    if (is_mounted && e->type != "swap") use->append("Open in Files", "fstab.open");
    if (where.vol) use->append("Show on the Drives page", "fstab.drives");
    if (use->get_n_items() > 0) m_fstab_model->append_section(use);

    auto c = Gio::Menu::create();
    c->append("Copy this line", "fstab.copy");
    c->append("Copy the whole file", "fstab.copy-all");
    m_fstab_model->append_section(c);
    if (auto a = std::dynamic_pointer_cast<Gio::SimpleAction>(m_fstab_actions->lookup_action("mount")))
        a->set_enabled(saved);
    popup(m_fstab_menu, at, x, y);
}

void Shell::on_fstab_for_volume() {  // start-up
    const model::Drive* d = m_drives.drive(m_menu_target.drive);
    if (!d) return;
    const model::Segment* s = m_drives.segment(m_menu_target);
    const model::Volume* v = model::innermost(s ? s->vol : &d->dev);
    if (!v) return;
    if (!m_fstab_read) on_fstab_read(true);
    on_nav("fstab");
    if (int id = fstab_entry_for(*v)) on_fstab_change(id);
    else on_fstab_add(v);
}

}  // namespace whip
