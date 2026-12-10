#include "HealthPage.hpp"

#include <gtkmm/gestureclick.h>

namespace whip {

namespace {

namespace W = widgets;

Gtk::Label* label(const std::string& name, const std::string& text, const char* cls = nullptr) {
    auto* l = Gtk::make_managed<W::Label>(W::unregistered, name, text);
    l->set_xalign(0);
    l->set_wrap(true);
    if (cls) l->add_css_class(cls);
    return l;
}

const char* chip_class(model::SmartHealth h) {
    switch (h) {
        case model::SmartHealth::Good:    return "ok";
        case model::SmartHealth::Watch:   return "note";
        case model::SmartHealth::Failing: return "stop";
        default:                          return "dim";
    }
}

void fact(Gtk::Box& into, const std::string& nm, const std::string& key, const std::string& value) {
    if (value.empty()) return;
    auto* row = Gtk::make_managed<W::Box>(W::unregistered, nm, Gtk::Orientation::HORIZONTAL, 12);
    auto* k = label(nm + ".k", key, "dim");
    k->set_width_chars(15);
    k->set_wrap(false);
    row->append(*k);
    auto* v = label(nm + ".v", value);
    v->set_hexpand(true);
    v->set_selectable(true);
    row->append(*v);
    into.append(*row);
}

}  // namespace

HealthPage::HealthPage()
    : W::Box("health.page", Gtk::Orientation::VERTICAL, 6),
      m_title("health.title", "Health"),
      m_sub("health.sub"),
      m_again("health.again", "Read again"),
      m_copy("health.copy", "Copy report"),
      m_scroll("health.scroll"),
      m_list("health.list", Gtk::Orientation::VERTICAL, 16) {
    set_margin_top(18);
    auto* top = Gtk::make_managed<W::Box>(W::unregistered, "health.top", Gtk::Orientation::HORIZONTAL, 12);
    auto* words = Gtk::make_managed<W::Box>(W::unregistered, "health.words", Gtk::Orientation::VERTICAL, 2);
    words->set_hexpand(true);
    m_title.add_css_class("hero-title");
    m_title.set_xalign(0);
    m_sub.add_css_class("hero-sub");
    m_sub.set_xalign(0);
    m_sub.set_wrap(true);
    words->append(m_title);
    words->append(m_sub);
    top->append(*words);
    for (auto* b : {&m_copy, &m_again}) {
        b->add_css_class("ghost");
        b->set_valign(Gtk::Align::CENTER);
        top->append(*b);
    }
    m_again.signal_clicked().connect([this] { m_sig_again.emit(); });
    m_copy.signal_clicked().connect([this] { m_sig_copy_all.emit(); });
    m_copy.set_tooltip_text("Every drive's health as text, to paste into a message");
    top->set_margin_start(32);
    top->set_margin_end(32);
    top->set_margin_bottom(8);
    append(*top);

    m_list.set_margin_start(28);
    m_list.set_margin_end(28);
    m_list.set_margin_bottom(28);
    m_scroll.set_child(m_list);
    m_scroll.set_vexpand(true);
    m_scroll.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    append(m_scroll);
    rebuild();
}

void HealthPage::set_drives(std::vector<model::Drive> drives) {
    m_drives = std::move(drives);
    rebuild();
}

void HealthPage::set_health(const std::string& path, model::SmartData s) {
    (s.source == "smartctl" ? m_smartctl : m_udisks)[path] = std::move(s);
    rebuild();
}

void HealthPage::set_busy(const std::string& path, const std::string& words) {
    if (words.empty()) m_busy.erase(path);
    else m_busy[path] = words;
    rebuild();
}

const model::SmartData* HealthPage::health(const std::string& path) const {
    auto u = m_udisks.find(path);
    auto c = m_smartctl.find(path);
    const model::SmartData* ud = u == m_udisks.end() ? nullptr : &u->second;
    const model::SmartData* sc = c == m_smartctl.end() ? nullptr : &c->second;
    if (sc && (sc->available || !ud || !ud->available)) return sc;   // the deeper look, unless it found less
    return ud;
}

std::string HealthPage::report(const std::string& path) const {
    for (const auto& d : m_drives)
        if (d.dev.path == path) {
            if (const auto* s = health(path)) return model::smart_report(d, *s);
            return model::drive_title(d) + " (" + d.dev.path + "): not read yet\n";
        }
    return {};
}

std::string HealthPage::report() const {
    std::string r = "Whip drive health\n\n";
    for (const auto& d : m_drives) r += report(d.dev.path) + "\n";
    return r;
}

void HealthPage::rebuild() {
    while (auto* c = m_list.get_first_child()) m_list.remove(*c);
    int good = 0, watch = 0, bad = 0, none = 0, waiting = 0;
    for (const auto& d : m_drives) {
        const auto* s = health(d.dev.path);
        if (!s) { ++waiting; continue; }
        switch (model::judge(*s, &d).health) {
            case model::SmartHealth::Good:    ++good; break;
            case model::SmartHealth::Watch:   ++watch; break;
            case model::SmartHealth::Failing: ++bad; break;
            default:                          ++none; break;
        }
    }
    std::string sub;
    if (m_drives.empty()) {
        sub = "No drives to look at.";
    } else {
        sub = std::to_string(m_drives.size()) + (m_drives.size() == 1 ? " drive: " : " drives: ");
        std::vector<std::string> parts;
        if (good) parts.push_back(std::to_string(good) + " good");
        if (watch) parts.push_back(std::to_string(watch) + " to keep an eye on");
        if (bad) parts.push_back(std::to_string(bad) + " failing");
        if (none) parts.push_back(std::to_string(none) + " with no health record");
        if (waiting) parts.push_back(std::to_string(waiting) + " still being read");
        for (std::size_t i = 0; i < parts.size(); ++i)
            sub += (i == 0 ? "" : i + 1 == parts.size() ? " and " : ", ") + parts[i];
        sub += ". Drives keep a record of their own wear and trouble; this is what each one says.";
    }
    m_sub.set_text(sub);
    m_copy.set_sensitive(!m_drives.empty());
    for (int i = 0; i < int(m_drives.size()); ++i) build_card(i);
}

void HealthPage::build_card(int index) {
    const model::Drive& d = m_drives[std::size_t(index)];
    const std::string nm = "health.card" + std::to_string(index);
    const model::SmartData* s = health(d.dev.path);

    auto* card = Gtk::make_managed<W::Box>(W::unregistered, nm, Gtk::Orientation::VERTICAL, 8);
    card->add_css_class("card");
    auto* head = Gtk::make_managed<W::Box>(W::unregistered, nm + ".head", Gtk::Orientation::HORIZONTAL, 12);
    auto* icon = Gtk::make_managed<W::Image>(W::unregistered, nm + ".icon");
    icon->set_from_icon_name(d.tran == "usb" || d.removable ? "drive-removable-media-symbolic"
                                                           : "drive-harddisk-symbolic");
    icon->set_pixel_size(32);
    head->append(*icon);
    auto* words = Gtk::make_managed<W::Box>(W::unregistered, nm + ".words", Gtk::Orientation::VERTICAL, 2);
    words->set_hexpand(true);
    auto* t = label(nm + ".name", model::drive_title(d), "card-title");
    t->set_wrap(false);
    words->append(*t);
    std::string sub = d.dev.path + "  ·  " + model::human_size(d.dev.size);
    if (!d.tran.empty()) sub += "  ·  " + model::bus_label(d.tran);
    words->append(*label(nm + ".sub", sub, "card-sub"));
    head->append(*words);

    model::SmartVerdict v;
    if (s) v = model::judge(*s, &d);
    auto* chip = label(nm + ".chip", s ? v.chip : "Reading…", "status-chip");
    chip->set_wrap(false);
    chip->add_css_class(s ? chip_class(v.health) : "dim");
    chip->set_valign(Gtk::Align::CENTER);
    head->append(*chip);
    card->append(*head);

    if (s) {
        card->append(*label(nm + ".words", v.words));
        for (std::size_t k = 0; k < v.reasons.size(); ++k)
            card->append(*label(nm + ".reason" + std::to_string(k), "• " + v.reasons[k],
                                v.health == model::SmartHealth::Failing ? "stop" : "note"));
        const auto facts = model::smart_facts(*s);
        if (!facts.empty()) {
            auto* fb = Gtk::make_managed<W::Box>(W::unregistered, nm + ".facts", Gtk::Orientation::VERTICAL, 2);
            for (std::size_t k = 0; k < facts.size(); ++k)
                fact(*fb, nm + ".f" + std::to_string(k), facts[k].first, facts[k].second);
            card->append(*fb);
        }
        if (!s->available && !s->why_none.empty())
            card->append(*label(nm + ".why", s->source + " said: " + s->why_none, "dim"));
    }

    // The deeper look -- not for things that can't have a record at all.
    if (model::smart_none_reason(d).empty()) {
        auto* row = Gtk::make_managed<W::Box>(W::unregistered, nm + ".actions", Gtk::Orientation::HORIZONTAL, 12);
        auto* b = Gtk::make_managed<W::Button>(W::unregistered, nm + ".smartctl", "Read with smartctl…");
        b->add_css_class("ghost");
        b->add_css_class("small");
        b->set_tooltip_text("Ask the drive directly with smartmontools (asks for your password)");
        const std::string path = d.dev.path;
        b->signal_clicked().connect([this, path] { m_sig_smartctl.emit(path); });
        auto busy = m_busy.find(d.dev.path);
        b->set_sensitive(busy == m_busy.end());
        row->append(*b);
        if (busy != m_busy.end()) row->append(*label(nm + ".busy", busy->second, "dim"));
        card->append(*row);
    }

    auto click = Gtk::GestureClick::create();
    click->set_button(3);
    click->set_propagation_phase(Gtk::PropagationPhase::CAPTURE);
    click->signal_pressed().connect([this, path = d.dev.path, card, c = click.get()](int, double x, double y) {
        c->set_state(Gtk::EventSequenceState::CLAIMED);
        m_sig_menu.emit(path, *card, x, y);
    });
    card->add_controller(click);
    m_list.append(*card);
}

}  // namespace whip
