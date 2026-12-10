#include "FormatDialog.hpp"
#include "DiskMap.hpp"
#include "Log.hpp"
#include "Lsblk.hpp"
#include "Look.hpp"
#include "UDisks.hpp"
#include "model/Busy.hpp"
#include "model/Help.hpp"

#include <gtkmm/entry.h>
#include <gtkmm/eventcontrollerkey.h>
#include <gtkmm/headerbar.h>
#include <gtkmm/scrolledwindow.h>
#include <gtkmm/spinner.h>

#include <cstdlib>

namespace whip {

namespace {

namespace W = widgets;

Gtk::Label* text(const std::string& name, const std::string& t, std::initializer_list<const char*> cls = {}) {
    auto* l = Gtk::make_managed<W::Label>(W::unregistered, name, t);
    l->set_xalign(0);
    l->set_wrap(true);
    l->set_max_width_chars(70);
    for (const char* c : cls) l->add_css_class(c);
    return l;
}

Gtk::Box* vbox(const std::string& name, int spacing) {
    return Gtk::make_managed<W::Box>(W::unregistered, name, Gtk::Orientation::VERTICAL, spacing);
}

}  // namespace

FormatDialog::FormatDialog(Gtk::Window& parent, const model::Theme& theme, UDisks& udisks,
                           model::Drive drive)
    : m_theme(theme), m_udisks(udisks), m_before(std::move(drive)), m_stack("format.stack") {
    set_name("format.window");
    set_title("Format " + model::drive_title(m_before));
    set_transient_for(parent);
    set_modal(true);
    set_default_size(720, 820);
    if (look::enabled()) {
        add_css_class("look");
        add_css_class("page-drives");
        add_css_class("tint-sky");
    }
    auto* hb = Gtk::make_managed<Gtk::HeaderBar>();
    set_titlebar(*hb);

    build_choose();
    build_running();
    build_results();
    m_stack.set_visible_child("start");
    set_child(m_stack);

    // Esc is Cancel -- except while the drive is being written.
    auto keys = Gtk::EventControllerKey::create();
    keys->signal_key_pressed().connect([this](guint k, guint, Gdk::ModifierType) {
        if (k == GDK_KEY_Escape && !m_running) { close(); return true; }
        return false;
    }, false);
    add_controller(keys);
    signal_close_request().connect([this] { return m_running; }, false);

    // Which formats this machine can make: UDisks2 knows which mkfs exist.
    for (const auto& c : model::format_choices()) {
        if (auto why = model::too_small(m_before, c); !why.empty()) {
            m_unavailable[c.id] = why;
            continue;
        }
        m_udisks.can_format(c.id, [this, id = c.id](bool ok, std::string missing) {
            const auto* c = model::find_choice(id);
            if (!ok && c)
                m_unavailable[id] = "Not installed: needs " + (missing.empty() ? c->program : missing) +
                                    ".  sudo dnf install " + c->fedora_pkg;
            update();
        });
    }
    update();
}

FormatDialog::~FormatDialog() = default;

void FormatDialog::build_choose() {
    auto* scroll = Gtk::make_managed<W::ScrolledWindow>(W::unregistered, "format.scroll");
    scroll->set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    scroll->set_vexpand(true);
    auto* page = vbox("format.choose", 10);
    page->set_margin(24);

    page->append(*text("format.title", "Format " + model::drive_title(m_before), {"hero-title"}));
    std::string sub = m_before.dev.path + "  ·  " + model::human_size(m_before.dev.size);
    if (auto b = model::bus_label(m_before.tran); !b.empty()) sub += "  ·  " + b;
    page->append(*text("format.sub", sub, {"hero-sub"}));

    page->append(*text("format.now", "Now", {"colour-group", "accent-text"}));
    auto* now = Gtk::make_managed<DiskMap>(m_theme);
    now->set_drive(&m_before);
    now->set_can_target(false);
    page->append(*now);

    page->append(*text("format.pick", "Pick a format", {"colour-group", "accent-text"}));
    Gtk::CheckButton* first = nullptr;
    for (const auto& c : model::format_choices()) {
        auto* radio = Gtk::make_managed<Gtk::CheckButton>();
        radio->set_name("format.radio." + c.id);
        if (first) radio->set_group(*first); else first = radio;

        auto* box = vbox("format.choice." + c.id, 2);
        box->add_css_class("card");
        box->set_hexpand(true);
        auto* head = Gtk::make_managed<W::Box>(W::unregistered, "format.choice.head", Gtk::Orientation::HORIZONTAL, 8);
        auto* title = text("format.choice.title", c.title, {"card-title"});
        title->set_hexpand(false);
        head->append(*title);
        head->append(*text("format.choice.tag", c.tagline + (c.recommended ? "  (recommended)" : ""), {"dim"}));
        box->append(*head);
        box->append(*text("format.choice.works", "Works with: " + c.works_with, {"card-sub"}));
        box->append(*text("format.choice.explain", c.explain));
        box->append(*text("format.choice.limits", "The catch: " + c.limits, {"card-sub"}));
        auto* avail = text("format.choice.avail", "", {"note"});
        avail->set_visible(false);
        box->append(*avail);
        radio->set_child(*box);
        radio->signal_toggled().connect([this, id = c.id, radio] {
            if (radio->get_active()) { m_fs = id; update(); }
        });
        m_radios[c.id] = radio;
        m_avail[c.id] = avail;
        page->append(*radio);
    }
    if (auto it = m_radios.find(m_fs); it != m_radios.end()) it->second->set_active(true);

    page->append(*text("format.label.h", "Name (label)", {"colour-group", "accent-text"}));
    m_label = Gtk::make_managed<Gtk::Entry>();
    m_label->set_name("format.label");
    m_label->set_placeholder_text("What the drive is called when you plug it in");
    m_label->signal_changed().connect([this] { update(); });
    page->append(*m_label);
    m_label_note = text("format.label.note", "", {"dim"});
    page->append(*m_label_note);

    page->append(*text("format.after", "After", {"colour-group", "accent-text"}));
    m_after_map = Gtk::make_managed<DiskMap>(m_theme);
    m_after_map->set_can_target(false);
    page->append(*m_after_map);

    const auto lost = model::erases(m_before);
    page->append(*text("format.erase.h", "This erases", {"colour-group", "accent-text"}));
    if (lost.empty())
        page->append(*text("format.erase.none", "Nothing: the drive is empty."));
    for (const auto& l : lost) page->append(*text("format.erase.line", "•  " + l, {"stop"}));
    if (const auto m = model::mounted_volumes(m_before); !m.empty())
        page->append(*text("format.erase.mounted",
                           "Mounted right now, so it will be unmounted first. Close any files "
                           "open on it.", {"note"}));

    m_sure = Gtk::make_managed<Gtk::CheckButton>(
        "I understand: everything on " + model::drive_title(m_before) + " (" + m_before.dev.path +
        ") is erased, and formatting can't be undone.");
    m_sure->set_name("format.sure");
    m_sure->set_margin_top(10);
    m_sure->signal_toggled().connect([this] { update(); });
    page->append(*m_sure);

    auto* bar = Gtk::make_managed<W::Box>(W::unregistered, "format.bar", Gtk::Orientation::HORIZONTAL, 12);
    bar->set_halign(Gtk::Align::END);
    bar->set_margin_top(12);
    auto* cancel = Gtk::make_managed<W::Button>(W::unregistered, "format.cancel", "Cancel");
    cancel->add_css_class("ghost");
    cancel->signal_clicked().connect([this] { close(); });
    bar->append(*cancel);
    m_go = Gtk::make_managed<W::Button>(W::unregistered, "format.go", "Format");
    m_go->add_css_class("destructive-action");
    m_go->add_css_class("act");
    m_go->signal_clicked().connect([this] { start(); });
    bar->append(*m_go);
    page->append(*bar);

    scroll->set_child(*page);
    m_stack.add(*scroll, "start");
}

void FormatDialog::build_running() {
    auto* page = vbox("format.running", 14);
    page->set_margin(32);
    page->set_valign(Gtk::Align::CENTER);
    auto* spin = Gtk::make_managed<Gtk::Spinner>();
    spin->add_css_class("big");
    spin->set_size_request(64, 64);
    spin->start();
    page->append(*spin);
    page->append(*text("format.running.title", "Formatting…", {"hero-title"}));
    page->append(*text("format.running.sub",
                       "Leave the drive plugged in. Your password may be asked for.", {"hero-sub"}));
    for (int i = 0; i < 8; ++i) {   // more than any plan has; unused ones stay hidden
        auto* l = text("format.step", "");
        l->set_visible(false);
        m_step_labels.push_back(l);
        page->append(*l);
    }
    m_stack.add(*page, "running");
}

void FormatDialog::build_results() {
    auto* page = vbox("format.results", 14);
    page->set_margin(32);
    page->set_valign(Gtk::Align::CENTER);
    m_result_title = text("format.result.title", "", {"hero-title"});
    m_result_body = text("format.result.body", "", {"hero-sub"});
    m_result_body->set_selectable(true);
    page->append(*m_result_title);
    page->append(*m_result_body);
    // After an unmount that failed: nothing was touched, so offer the way on.
    m_result_warn = text("format.result.warn", model::force_unmount_warning(), {"note"});
    m_result_warn->set_visible(false);
    page->append(*m_result_warn);
    auto* row = Gtk::make_managed<W::Box>(W::unregistered, "format.result.buttons", Gtk::Orientation::HORIZONTAL, 10);
    m_retry = Gtk::make_managed<W::Button>(W::unregistered, "format.retry", "Try again");
    m_retry->add_css_class("ghost");
    m_retry->signal_clicked().connect([this] { start(false); });
    m_force = Gtk::make_managed<W::Button>(W::unregistered, "format.force", "Force unmount and format");
    m_force->add_css_class("act");
    m_force->add_css_class("destructive-action");
    m_force->signal_clicked().connect([this] { start(true); });
    m_retry->set_visible(false);
    m_force->set_visible(false);
    row->append(*m_retry);
    row->append(*m_force);
    page->append(*row);
    auto* close_btn = Gtk::make_managed<W::Button>(W::unregistered, "format.close", "Close");
    close_btn->add_css_class("ghost");
    close_btn->set_halign(Gtk::Align::START);
    close_btn->signal_clicked().connect([this] { close(); });
    page->append(*close_btn);
    m_stack.add(*page, "results");
}

void FormatDialog::update() {
    for (const auto& [id, lbl] : m_avail) {
        auto it = m_unavailable.find(id);
        const bool off = it != m_unavailable.end();
        lbl->set_visible(off);
        if (off) lbl->set_text(it->second);
        m_radios[id]->set_sensitive(!off);
    }
    // A greyed choice that was picked hands over to the first one that works.
    if (m_unavailable.count(m_fs))
        for (const auto& c : model::format_choices())
            if (!m_unavailable.count(c.id)) { m_radios[c.id]->set_active(true); m_fs = c.id; break; }

    const auto* c = model::find_choice(m_fs);
    if (!c || !m_label) return;
    const std::string raw = m_label->get_text();
    m_plan = model::make_plan(m_before, *c, raw);
    if (raw.empty())
        m_label_note->set_text("No name. Files and the desktop will show its size instead.");
    else if (m_plan.label != raw)
        m_label_note->set_text(c->title + " will store it as “" + m_plan.label + "” (up to " +
                               std::to_string(c->label_max) + " characters" +
                               (c->kind == model::FsKind::Fat32 ? ", capitals, no punctuation" : "") + ").");
    else
        m_label_note->set_text("Up to " + std::to_string(c->label_max) + " characters for " + c->title + ".");

    m_after = model::preview(m_before, m_plan);
    if (m_after_map) m_after_map->set_drive(&m_after);
    if (m_go) m_go->set_sensitive(m_sure && m_sure->get_active() && !m_unavailable.count(m_fs));
}

void FormatDialog::start(bool force) {
    if (m_running) return;
    m_running = true;
    // Read the drive again NOW: what is mounted may have changed since the
    // dialog opened (the desktop mounts a freshly formatted stick by itself).
    if (const char* f = std::getenv("WHIP_LSBLK_FILE"); !f || !*f) {
        std::string error;
        const std::string json = run_lsblk(m_before.dev.path, error);
        auto fresh = error.empty() ? model::parse_lsblk(json, &error) : std::vector<model::Drive>{};
        if (fresh.size() == 1 && fresh[0].dev.path == m_before.dev.path && fresh[0].dev.size == m_before.dev.size) {
            m_before = std::move(fresh[0]);
            if (auto lg = log::get(log::Area::Io))
                lg->info("format: read {} again: {} mounted", m_before.dev.path,
                         model::mounted_volumes(m_before).size());
        } else if (auto lg = log::get(log::Area::Io)) {
            lg->warn("format: couldn't read {} again ({}); using the earlier reading", m_before.dev.path,
                     error.empty() ? "it changed" : error);
        }
    }
    const auto words = model::steps(m_before, m_plan);
    for (std::size_t i = 0; i < m_step_labels.size(); ++i) {
        m_step_labels[i]->set_visible(i < words.size());
        if (i < words.size()) m_step_labels[i]->set_text("○  " + words[i]);
    }
    m_stack.set_visible_child("running");
    m_udisks.format_drive(
        m_before, m_plan,
        [this, words](int i) {
            for (int k = 0; k < int(words.size()) && k < int(m_step_labels.size()); ++k)
                m_step_labels[std::size_t(k)]->set_text(
                    std::string(k < i ? "✓  " : k == i ? "✱  " : "○  ") + words[std::size_t(k)]);
        },
        [this](std::string error, int failed) { finish(error, failed); }, force);
}

void FormatDialog::finish(const std::string& error, int failed) {
    m_running = false;
    const auto* c = model::find_choice(m_fs);
    m_result_warn->set_visible(false);
    m_retry->set_visible(false);
    m_force->set_visible(false);
    const int unmounts = int(model::mounted_volumes(m_before).size());
    if (error.empty()) {
        m_result_title->set_text("Done");
        m_result_body->set_text(model::drive_title(m_before) + " is now " + (c ? c->title : m_fs) +
                                (m_plan.label.empty() ? std::string{} : ", named “" + m_plan.label + "”") +
                                ". Open it in Files to start using it.");
        m_result_title->remove_css_class("stop");
        m_result_title->add_css_class("ok");
    } else if (failed >= 0 && failed < unmounts) {
        // The unmount failed: nothing was written. Say who holds it.
        const auto busy = model::find_holders(model::mount_points_under(m_before.dev),
                                              model::device_paths_under(m_before.dev));
        if (auto lg = log::get(log::Area::Io))
            for (const auto& h : busy.holders) lg->info("busy: {} ({}) {}", h.name, h.pid, h.how);
        m_result_title->set_text("Couldn't unmount it");
        m_result_body->set_text(error + "\n\nNothing on the drive was changed.\n\n" + model::busy_words(busy));
        m_result_title->add_css_class("stop");
        m_result_warn->set_visible(true);
        m_retry->set_visible(true);
        m_force->set_visible(true);
    } else {
        m_result_title->set_text("Formatting stopped");
        std::string body = error + "\n\nThe drive may be half-formatted. Its data should be "
                           "treated as gone; format it again to make it usable.";
        // "Device or resource busy": something still holds the drive (often
        // what a force unmount left behind). Name it.
        if (error.find("busy") != std::string::npos)
            body += "\n\n" + model::busy_words(model::find_holders(model::mount_points_under(m_before.dev),
                                                                     model::device_paths_under(m_before.dev)));
        m_result_body->set_text(body);
        m_result_title->add_css_class("stop");
    }
    m_stack.set_visible_child("results");
    m_sig_done.emit();
}

}  // namespace whip
