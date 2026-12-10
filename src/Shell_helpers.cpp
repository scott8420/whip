#include "Shell.hpp"
#include "Lsblk.hpp"
#include "Log.hpp"
#include "Look.hpp"
#include "model/Drives.hpp"
#include "model/Look.hpp"
#include "model/Probe.hpp"

#include <gdkmm/clipboard.h>
#include <gdkmm/display.h>
#include <gtkmm/editable.h>
#include <gtkmm/stylecontext.h>
#include <gtkmm/textview.h>
#include <glibmm/fileutils.h>
#include <glibmm/miscutils.h>
#include <glibmm/spawn.h>
#include <glibmm/main.h>
#include "UDisks.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include "model/Smart.hpp"

// Shell_helpers.cpp -- HELPERS: sync and orchestration.

namespace whip {

// Run lsblk and hand its JSON to the model. Synchronous on purpose: lsblk
// reads sysfs and answers in milliseconds, and a reading that is half there
// is worse than a short wait. UDisks2 replaces this when the first job that
// writes arrives (ARCHITECTURE, "Reading vs changing").
//
// WHIP_LSBLK_FILE=<file> reads that file instead of running lsblk: a saved
// `lsblk -J -b -o ...` from another machine, or tests/fixtures/*.json, so a
// drive layout can be looked at without owning the hardware.
void Shell::read_drives() {  // helper
    std::string out, err;
    int status = 0;
    std::string error;
    if (const char* f = std::getenv("WHIP_LSBLK_FILE"); f && *f) {
        try { out = Glib::file_get_contents(f); }
        catch (const Glib::Error& e) { error = std::string("couldn't read ") + f + ": " + e.what(); }
        if (auto lg = log::get(log::Area::Drives)) lg->info("reading {} instead of lsblk", f);
    } else {
        out = run_lsblk("", error);
    }
    std::vector<model::Drive> drives;
    if (error.empty()) drives = model::parse_lsblk(out, &error);
    if (auto lg = log::get(log::Area::Drives)) {
        if (error.empty()) lg->info("read {} block device(s)", drives.size());
        else               lg->error("{}", error);
        // Every device, and why one is left out: the first thing to read
        // when a drive doesn't appear.
        for (const auto& d : drives) {
            const auto why = model::hidden_why(d, m_drives.show_loops());
            if (why.empty())
                lg->info("  {} {} {} {} rm={} -> shown", d.dev.path, d.dev.type,
                         model::human_size(d.dev.size), d.tran.empty() ? "-" : d.tran, d.removable);
            else
                lg->info("  {} -> hidden: {}", d.dev.path, why);
        }
    }
    m_all_drives = drives;
    if (m_fstab_read) fstab_show();   // plugged in / mounted, line by line
    m_iso.set_drives(drives, m_drives.show_loops());
    m_usage.set_drives(drives);
    {   // s006: every shown drive's health, read again (cheap, no password)
        std::vector<model::Drive> keep;
        std::set<std::string> seen;   // one card per NVMe controller (namespaces share a record)
        for (const auto& d : drives)
            if (model::shown(d, m_drives.show_loops()) && seen.insert(model::health_key(d)).second) keep.push_back(d);
        m_health.set_drives(std::move(keep));
    }
    m_drives.show(std::move(drives), error);
    // A format changes what is on a stick, not its USB facts: tell the probe.
    if (m_page == "probe") on_probe();
    on_health();
}

// A plug-in is a burst of UDisks2 signals (the drive, its table, each
// partition, the automount): wait for quiet, then read once.
void Shell::queue_read_drives() {  // helper
    m_reread.disconnect();
    m_reread = Glib::signal_timeout().connect([this] {
        if (auto lg = log::get(log::Area::Drives)) lg->info("UDisks2 reported a change: reading again");
        read_drives();
        return false;
    }, 700);
}

// ── the kernel log, for the probe ──────────────────────────────────────────
// journalctl -k (Fedora lets the desktop's first user read it), else dmesg.
// WHIP_KLOG_FILE reads a file instead, for testing. `note` says why there is
// no log, in words for the page.
std::string Shell::read_kernel_log(std::string& note) const {  // helper
    note.clear();
    if (const char* f = std::getenv("WHIP_KLOG_FILE"); f && *f) {
        try { return Glib::file_get_contents(f); } catch (const Glib::Error&) {}
        note = std::string("Couldn't read ") + f + ".";
        return {};
    }
    const std::vector<std::vector<std::string>> tries = {
        {"journalctl", "-k", "-b", "--no-pager", "-o", "short", "-n", "3000"},
        {"dmesg"},
    };
    for (const auto& argv : tries) {
        std::string out, err;
        int status = -1;
        try {
            Glib::spawn_sync("", argv, Glib::SpawnFlags::SEARCH_PATH, {}, &out, &err, &status);
        } catch (const Glib::Error&) { continue; }
        // journalctl without permission prints a hint and exits 0 with no
        // kernel lines; count the lines that look like the kernel's.
        if (status == 0 && out.find("kernel") != std::string::npos) return out;
        if (status == 0 && argv[0] == "dmesg" && !out.empty()) return out;
    }
    note = "The kernel log isn't readable by your account, so the cards can't quote it "
           "(in a terminal, `sudo dmesg | tail -40` shows it).";
    return {};
}

void Shell::probe_tick() {  // helper
    const char* root = std::getenv("WHIP_SYS_ROOT");
    const auto now = model::probe_signature(model::probe_usb(root && *root ? root : "/sys"));
    if (now != m_probe_sig) on_probe();
}

// ── which drive cards are folded ───────────────────────────────────────────
std::string Shell::view_file() const {  // helper
    return Glib::build_filename(Glib::get_user_config_dir(), "whip", "view.json");
}

void Shell::load_view() {  // helper
    const std::string path = view_file();
    if (!Glib::file_test(path, Glib::FileTest::EXISTS)) return;
    model::Folds f;
    std::string why;
    try {
        if (!f.from_json(Glib::file_get_contents(path), &why))
            if (auto lg = log::get(log::Area::Drives)) lg->warn("{}: {}", path, why);
    } catch (const Glib::Error& e) {
        if (auto lg = log::get(log::Area::Drives)) lg->warn("{}: {}", path, e.what());
    }
    m_drives.set_folds(std::move(f));
}

void Shell::save_view() {  // helper
    const std::string path = view_file();
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec);
    const std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f << m_drives.folds().to_json();
        if (!f) return;
    }
    std::filesystem::rename(tmp, path, ec);
    if (ec)
        if (auto lg = log::get(log::Area::Drives)) lg->error("couldn't save {}: {}", path, ec.message());
}

// The UI resolves the XDG path (the seam); the model only sees text.
std::string Shell::theme_file() const {  // helper
    return Glib::build_filename(Glib::get_user_config_dir(), "whip", "colours.json");
}

void Shell::load_theme() {  // helper
    const std::string path = theme_file();
    if (!Glib::file_test(path, Glib::FileTest::EXISTS)) return;
    std::string text, why;
    try { text = Glib::file_get_contents(path); } catch (const Glib::Error& e) { why = e.what(); }
    if (why.empty() && !m_theme.from_json(text, &why)) why = "not a JSON object";
    if (auto lg = log::get(log::Area::Theme)) {
        if (!why.empty()) lg->warn("{}: {}", path, why);
        lg->info("loaded {} custom colour(s)", m_theme.changed().size());
    }
}

// Write beside, then rename: a crash mid-write never leaves half a file.
void Shell::save_theme() {  // helper
    const std::string path = theme_file();
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec);
    const std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f << m_theme.to_json();
        if (!f) {
            if (auto lg = log::get(log::Area::Theme)) lg->error("couldn't write {}", tmp);
            return;
        }
    }
    std::filesystem::rename(tmp, path, ec);
    if (ec)
        if (auto lg = log::get(log::Area::Theme)) lg->error("couldn't save {}: {}", path, ec.message());
}

// The user's colours as a stylesheet over look.css, one provider replaced in
// place; then the pages repaint what they draw themselves.
void Shell::apply_theme() {  // helper
    if (look::enabled()) {
        std::vector<std::string> pages;
        for (const auto& e : model::look::whip_nav())
            if (!e.section) pages.push_back(e.id);
        if (!m_theme_css) {
            m_theme_css = Gtk::CssProvider::create();
            m_theme_css->signal_parsing_error().connect(
                [](const Glib::RefPtr<const Gtk::CssSection>&, const Glib::Error& e) {
                    if (auto lg = log::get(log::Area::Theme)) lg->warn("theme css: {}", e.what());
                });
            if (auto display = Gdk::Display::get_default())
                Gtk::StyleContext::add_provider_for_display(
                    display, m_theme_css, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 10);
        }
        m_theme_css->load_from_data(model::theme_css(m_theme, pages));
    }
    m_drives.repaint_colours();
    m_usage.repaint_colours();
    m_colours.refresh();
}

void Shell::update_undo_ui() {  // helper
    // Two journals: the Start-up page's draft, and the colours (everywhere else).
    const bool f = m_page == "fstab";
    if (m_act_undo) m_act_undo->set_enabled(f ? m_fstab_journal.can_undo() : m_journal.can_undo());
    if (m_act_redo) m_act_redo->set_enabled(f ? m_fstab_journal.can_redo() : m_journal.can_redo());
    const std::string u = f ? m_fstab_journal.undo_label() : m_journal.undo_label();
    const std::string r = f ? m_fstab_journal.redo_label() : m_journal.redo_label();
    if (m_edit_menu) {
        m_edit_menu->remove_all();
        m_edit_menu->append(u.empty() ? "Undo" : "Undo " + u, "win.undo");
        m_edit_menu->append(r.empty() ? "Redo" : "Redo " + r, "win.redo");
    }
}

// Aim a popover at (x, y) in `at`. The popovers hang from m_body, so the
// point is carried into m_body's coordinates.
void Shell::popup(Gtk::PopoverMenu& menu, Gtk::Widget& at, double x, double y) {  // helper
    double bx = x, by = y;
    if (!at.translate_coordinates(m_body, x, y, bx, by)) { bx = x; by = y; }
    menu.set_pointing_to(Gdk::Rectangle(int(bx), int(by), 1, 1));
    menu.popup();
}

void Shell::copy_text(const std::string& text) {  // helper
    get_clipboard()->set_text(text);
    if (auto lg = log::get(log::Area::Shell)) lg->info("copied: {}", text);
}

bool Shell::focus_is_text() const {  // helper
    for (const Gtk::Widget* w = get_focus(); w; w = w->get_parent())
        if (dynamic_cast<const Gtk::TextView*>(w) || dynamic_cast<const Gtk::Editable*>(w)) return true;
    return false;
}

}  // namespace whip

namespace whip {

// A reading for one drive: the Health page, and the Drives page's details
// panel (chip + words).
void Shell::health_arrived(const std::string& path, model::SmartData s) {  // helper
    m_health.set_health(path, std::move(s));
    std::map<std::string, std::pair<std::string, std::string>> h;
    for (const auto& d : m_health.drives())
        if (const auto* sd = m_health.health(d.dev.path)) {
            const auto v = model::judge(*sd, &d);
            std::string words = v.words;
            for (const auto& r : v.reasons) words += " " + r;
            h[d.dev.path] = {v.chip, words};
        }
    m_drives.set_health(std::move(h));
}

}  // namespace whip
