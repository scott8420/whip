#include "FstabDialog.hpp"
#include "Look.hpp"

#include <glibmm/markup.h>
#include <gtkmm/eventcontrollerkey.h>
#include <gtkmm/headerbar.h>
#include <gtkmm/scrolledwindow.h>
#include <gtkmm/stringlist.h>

namespace whip {

namespace {

namespace W = widgets;
constexpr const char* kWait = "x-systemd.device-timeout";

Gtk::Label* text(const std::string& name, const std::string& t, const char* cls = nullptr) {
    auto* l = Gtk::make_managed<W::Label>(W::unregistered, name, t);
    l->set_xalign(0);
    l->set_wrap(true);
    l->set_max_width_chars(70);
    if (cls) l->add_css_class(cls);
    return l;
}

Gtk::Label* mono(const std::string& name, const std::string& t, const char* cls = nullptr) {
    auto* l = text(name, "", cls);
    l->set_markup("<tt>" + Glib::Markup::escape_text(t) + "</tt>");
    l->set_selectable(true);
    l->set_wrap_mode(Pango::WrapMode::CHAR);
    return l;
}

void look_of(Gtk::Window& w) {
    if (!look::enabled()) return;
    w.add_css_class("look");
    w.add_css_class("page-fstab");
    w.add_css_class("tint-indigo");
}

void escape_closes(Gtk::Window& w) {
    auto keys = Gtk::EventControllerKey::create();
    keys->signal_key_pressed().connect([&w](guint k, guint, Gdk::ModifierType) {
        if (k == GDK_KEY_Escape) { w.close(); return true; }
        return false;
    }, false);
    w.add_controller(keys);
}

Gtk::Entry* field(Gtk::Box& into, const std::string& name, const std::string& caption, const std::string& hint) {
    auto* row = Gtk::make_managed<W::Box>(W::unregistered, name + ".row", Gtk::Orientation::HORIZONTAL, 12);
    auto* k = text(name + ".k", caption, "dim");
    k->set_width_chars(12);
    k->set_wrap(false);
    row->append(*k);
    auto* e = Gtk::make_managed<Gtk::Entry>();
    e->set_name(name);
    e->set_hexpand(true);
    e->set_placeholder_text(hint);
    row->append(*e);
    into.append(*row);
    return e;
}

}  // namespace

FstabDialog::FstabDialog(Gtk::Window& parent, std::vector<model::Drive> drives,
                         std::vector<model::FstabEntry> others, std::optional<model::FstabEntry> was,
                         std::vector<Choice> choices, int pick)
    : m_drives(std::move(drives)), m_others(std::move(others)), m_was(std::move(was)),
      m_choices(std::move(choices)) {
    set_name("fstabedit.window");
    set_title(m_was ? "Change a start-up mount" : "Mount a drive at start-up");
    set_transient_for(parent);
    set_modal(true);
    set_default_size(680, -1);
    look_of(*this);
    set_titlebar(*Gtk::make_managed<Gtk::HeaderBar>());

    auto* page = Gtk::make_managed<W::Box>(W::unregistered, "fstabedit.page", Gtk::Orientation::VERTICAL, 10);
    page->set_margin(24);
    page->append(*text("fstabedit.title", m_was ? "Change " + (m_was->type == "swap" ? "swap" : m_was->dir)
                                                : "Mount a drive at start-up", "hero-title"));
    if (m_was)
        page->append(*text("fstabedit.what", model::describe(*m_was, m_drives, {}).what, "accent-text"));
    page->append(*text("fstabedit.sub", m_was
        ? "This changes the line on the Start-up page. Nothing is written until you Save there."
        : "Pick a drive and a folder: every time the computer starts, the drive appears there. "
          "Nothing is written until you Save on the Start-up page.", "hero-sub"));

    if (!m_was) {
        std::vector<Glib::ustring> titles;
        for (const auto& c : m_choices) titles.push_back(c.title);
        m_pick = Gtk::make_managed<Gtk::DropDown>(Gtk::StringList::create(titles));
        m_pick->set_name("fstabedit.pick");
        if (pick >= 0 && pick < int(m_choices.size())) m_pick->set_selected(guint(pick));
        m_pick->property_selected().signal_changed().connect([this] {
            const guint k = m_pick->get_selected();
            if (k < m_choices.size()) from_entry(m_choices[k].entry);
        });
        auto* row = Gtk::make_managed<W::Box>(W::unregistered, "fstabedit.pick.row", Gtk::Orientation::HORIZONTAL, 12);
        auto* k = text("fstabedit.pick.k", "Drive", "dim");
        k->set_width_chars(12);
        k->set_wrap(false);
        row->append(*k);
        m_pick->set_hexpand(true);
        row->append(*m_pick);
        page->append(*row);
    }
    m_spec = field(*page, "fstabedit.spec", m_was ? "Drive" : "Found by", "UUID=…  or  LABEL=…");
    m_dir = field(*page, "fstabedit.dir", "Folder", "/mnt/data");
    m_type = field(*page, "fstabedit.type", "Format", "ext4, btrfs, vfat, exfat, ntfs3… or auto");
    m_opts = field(*page, "fstabedit.opts", "Options", "defaults");
    if (m_was && m_was->type == "swap") m_dir->set_sensitive(false);

    auto* ticks = Gtk::make_managed<W::Box>(W::unregistered, "fstabedit.ticks", Gtk::Orientation::VERTICAL, 2);
    ticks->set_margin_start(4);
    auto tick = [&](const char* name, const char* words, const char* tip) {
        auto* c = Gtk::make_managed<Gtk::CheckButton>(words);
        c->set_name(std::string("fstabedit.") + name);
        c->set_tooltip_text(tip);
        ticks->append(*c);
        return c;
    };
    m_nofail = tick("nofail", "Start even if it's missing (nofail)",
                    "Without it, start-up stops at an emergency prompt when the drive isn't there");
    m_wait = tick("wait", "Wait at most 10 seconds for it at start-up",
                  "x-systemd.device-timeout=10s. Without it systemd waits 90 seconds for a missing drive");
    m_auto = tick("automount", "Mount it the first time something opens the folder (x-systemd.automount)",
                  "Start-up doesn't wait for it at all; the folder mounts on first use");
    m_noauto = tick("noauto", "Don't mount it at start-up; only when asked (noauto)",
                    "The line stays as a recipe: Mount now uses it when you want the drive");
    m_ro = tick("ro", "Read-only (ro)", "Nothing on it can be changed while mounted this way");
    m_show = tick("show", "Show it in Files' sidebar (x-gvfs-show)", "Mounts outside /media are hidden from Files unless asked");
    m_fsck = tick("fsck", "Check it for errors at start-up (fsck)",
                  "The last number of the line: 2 checks it after /, 0 never. ext4 can; Btrfs, XFS and FAT don't need it");
    for (auto* c : {m_nofail, m_wait, m_auto, m_noauto, m_ro, m_show, m_fsck})
        c->signal_toggled().connect([this, c] { if (!m_quiet) opts_from_ticks(c); });
    page->append(*ticks);

    page->append(*text("fstabedit.line.k", "The line", "accent-text"));
    m_line = mono("fstabedit.line", "");
    page->append(*m_line);
    m_problems = text("fstabedit.problems", "");
    page->append(*m_problems);
    if (m_was && model::is_system(*m_was)) {
        m_sure = Gtk::make_managed<Gtk::CheckButton>(
            "I understand: a mistake in this line can stop the computer starting");
        m_sure->set_name("fstabedit.sure");
        m_sure->signal_toggled().connect([this] { update(); });
        page->append(*m_sure);
    }

    for (auto* e : {m_spec, m_dir, m_type, m_opts})
        e->signal_changed().connect([this, e] {
            if (m_quiet) return;
            if (e == m_opts) ticks_from_opts();
            update();
        });

    auto* bar = Gtk::make_managed<W::Box>(W::unregistered, "fstabedit.bar", Gtk::Orientation::HORIZONTAL, 12);
    bar->set_halign(Gtk::Align::END);
    auto* cancel = Gtk::make_managed<W::Button>(W::unregistered, "fstabedit.cancel", "Cancel");
    cancel->add_css_class("ghost");
    cancel->signal_clicked().connect([this] { close(); });
    bar->append(*cancel);
    if (m_was) signal_show().connect([this, cancel] {   // not the device field, all selected
        cancel->grab_focus();
        m_spec->select_region(0, 0);
    });
    auto* go = Gtk::make_managed<W::Button>(W::unregistered, "fstabedit.go", m_was ? "Keep the change" : "Add");
    go->add_css_class("act");
    go->signal_clicked().connect([this] {
        m_sig_keep.emit(entry());
        close();
    });
    m_go = go;
    bar->append(*go);
    page->append(*bar);
    set_child(*page);
    escape_closes(*this);

    if (m_was) from_entry(*m_was);
    else if (!m_choices.empty()) from_entry(m_choices[m_pick ? m_pick->get_selected() : 0].entry);
    else update();
}

void FstabDialog::from_entry(const model::FstabEntry& e) {
    m_quiet = true;
    m_spec->set_text(e.spec);
    m_dir->set_text(e.dir);
    m_type->set_text(e.type);
    m_opts->set_text(e.opts);
    m_order = e.order;
    m_fields = e.fields;
    m_quiet = false;
    ticks_from_opts();
    m_quiet = true;
    m_fsck->set_active(e.passno > 0);
    m_quiet = false;
    update();
}

void FstabDialog::ticks_from_opts() {
    const std::string o = m_opts->get_text();
    m_quiet = true;
    m_nofail->set_active(model::has_opt(o, "nofail"));
    m_wait->set_active(model::has_opt(o, kWait));
    m_auto->set_active(model::has_opt(o, "x-systemd.automount"));
    m_noauto->set_active(model::has_opt(o, "noauto"));
    m_ro->set_active(model::has_opt(o, "ro"));
    m_show->set_active(model::has_opt(o, "x-gvfs-show"));
    m_quiet = false;
}

void FstabDialog::opts_from_ticks(Gtk::CheckButton* which) {
    std::string o = m_opts->get_text();
    if (which == m_nofail) o = model::set_opt(o, "nofail", m_nofail->get_active());
    if (which == m_wait) o = model::set_opt_value(o, kWait, m_wait->get_active() ? "10s" : "");
    if (which == m_auto) o = model::set_opt(o, "x-systemd.automount", m_auto->get_active());
    if (which == m_noauto) o = model::set_opt(o, "noauto", m_noauto->get_active());
    if (which == m_ro) {
        o = model::set_opt(o, "ro", m_ro->get_active());
        if (m_ro->get_active()) o = model::set_opt(o, "rw", false);
    }
    if (which == m_show) o = model::set_opt(o, "x-gvfs-show", m_show->get_active());
    m_quiet = true;
    m_opts->set_text(o);
    m_quiet = false;
    update();
}

model::FstabEntry FstabDialog::entry() const {
    model::FstabEntry e;
    e.spec = m_spec->get_text();
    e.dir = m_dir->get_text();
    e.type = m_type->get_text();
    e.opts = m_opts->get_text();
    e.freq = m_was ? m_was->freq : 0;
    const int was_pass = m_was ? m_was->passno : 0;
    e.passno = m_fsck->get_active() ? (was_pass > 0 ? was_pass : e.dir == "/" ? 1 : 2) : 0;
    e.fields = 6;   // UDisks writes all six
    e.order = m_order;
    return e;
}

void FstabDialog::update() {
    if (!m_go || !m_line) return;
    const auto e = entry();
    const auto c = model::check_entry(e, m_others, m_was, m_drives);
    m_line->set_markup("<tt>" + Glib::Markup::escape_text(model::entry_line(e)) + "</tt>");
    std::string p;
    for (const auto& s : c.errors) p += (p.empty() ? "" : "\n") + ("✗  " + s);
    for (const auto& s : c.warnings) p += (p.empty() ? "" : "\n") + ("!  " + s);
    m_problems->set_text(p);
    m_problems->set_visible(!p.empty());
    m_problems->remove_css_class("stop");
    m_problems->remove_css_class("note");
    m_problems->add_css_class(c.errors.empty() ? "note" : "stop");
    const bool same = m_was && model::same_line(*m_was, e);
    m_go->set_sensitive(c.errors.empty() && !same && (!m_sure || m_sure->get_active()) &&
                        (m_was || !m_choices.empty() || !e.spec.empty()));
}

// ── Save ────────────────────────────────────────────────────────────────────

FstabSaveDialog::FstabSaveDialog(Gtk::Window& parent, const std::vector<model::FstabDraft::Change>& changes,
                                 const std::vector<std::string>& checks, bool checked, const std::string& backup) {
    set_name("fstabsave.window");
    set_title("Save to /etc/fstab");
    set_transient_for(parent);
    set_modal(true);
    set_default_size(720, 560);
    look_of(*this);
    set_titlebar(*Gtk::make_managed<Gtk::HeaderBar>());

    auto* page = Gtk::make_managed<W::Box>(W::unregistered, "fstabsave.page", Gtk::Orientation::VERTICAL, 10);
    page->set_margin(24);
    page->append(*text("fstabsave.title", "Save to /etc/fstab", "hero-title"));
    page->append(*text("fstabsave.sub",
        std::to_string(changes.size()) + (changes.size() == 1 ? " change" : " changes") +
        ". UDisks writes them (it asks for your password) and keeps the file's comments. "
        "They take effect the next time the computer starts; Mount now on a line mounts it today.", "hero-sub"));

    auto* list = Gtk::make_managed<W::Box>(W::unregistered, "fstabsave.list", Gtk::Orientation::VERTICAL, 8);
    using K = model::FstabDraft::Change::Kind;
    for (std::size_t i = 0; i < changes.size(); ++i) {
        const auto& c = changes[i];
        const std::string nm = "fstabsave.c" + std::to_string(i);
        auto* box = Gtk::make_managed<W::Box>(W::unregistered, nm, Gtk::Orientation::VERTICAL, 2);
        box->add_css_class("detail");
        box->append(*text(nm + ".words", c.words(), "card-title"));
        if (c.before) box->append(*mono(nm + ".old", (c.kind == K::Remove ? "−  " : "was  ") + model::entry_line(*c.before),
                                        c.kind == K::Remove ? "stop" : "dim"));
        if (c.after) box->append(*mono(nm + ".new", (c.kind == K::Add ? "+  " : "now  ") + model::entry_line(*c.after), "ok"));
        list->append(*box);
    }
    if (!checks.empty()) {
        list->append(*text("fstabsave.checks.k", "findmnt checked the new file and says:", "accent-text"));
        for (std::size_t i = 0; i < checks.size(); ++i)
            list->append(*text("fstabsave.check" + std::to_string(i), "•  " + checks[i], "note"));
    } else {
        list->append(*text("fstabsave.checks.k", checked ? "findmnt checked the new file: nothing wrong."
                                                         : "findmnt couldn't check the new file (is util-linux there?).",
                           checked ? "ok" : "dim"));
    }
    list->append(*text("fstabsave.backup", "A copy of the file as it is now goes to " + backup +
                                           ". Undo after saving: Ctrl+Z on the Start-up page, then Save again.", "dim"));
    auto* scroll = Gtk::make_managed<Gtk::ScrolledWindow>();
    scroll->set_child(*list);
    scroll->set_vexpand(true);
    scroll->set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    page->append(*scroll);

    auto* bar = Gtk::make_managed<W::Box>(W::unregistered, "fstabsave.bar", Gtk::Orientation::HORIZONTAL, 12);
    bar->set_halign(Gtk::Align::END);
    auto* cancel = Gtk::make_managed<W::Button>(W::unregistered, "fstabsave.cancel", "Cancel");
    cancel->add_css_class("ghost");
    cancel->signal_clicked().connect([this] { close(); });
    bar->append(*cancel);
    auto* go = Gtk::make_managed<W::Button>(W::unregistered, "fstabsave.go", "Save to /etc/fstab");
    go->add_css_class("act");
    go->signal_clicked().connect([this] {
        m_sig_save.emit();
        close();
    });
    bar->append(*go);
    page->append(*bar);
    set_child(*page);
    escape_closes(*this);
    go->grab_focus();   // not the first selectable line (it would show selected)
}

}  // namespace whip
