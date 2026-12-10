#include "ProbePage.hpp"
#include "model/Drives.hpp"

#include <glibmm/markup.h>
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

const char* chip_class(model::Health h) {
    switch (h) {
        case model::Health::Works:    return "ok";
        case model::Health::NoMedium: return "note";
        default:                      return "stop";
    }
}

// One "Port  2-1" line: the key dim, the value plain.
void fact(Gtk::Box& into, const std::string& nm, const std::string& key, const std::string& value) {
    if (value.empty()) return;
    auto* row = Gtk::make_managed<W::Box>(W::unregistered, nm, Gtk::Orientation::HORIZONTAL, 12);
    auto* k = label(nm + ".k", key, "dim");
    k->set_width_chars(8);
    k->set_wrap(false);
    row->append(*k);
    auto* v = label(nm + ".v", value);
    v->set_hexpand(true);
    v->set_selectable(true);
    row->append(*v);
    into.append(*row);
}

}  // namespace

ProbePage::ProbePage()
    : W::Box("probe.page", Gtk::Orientation::VERTICAL, 6),
      m_title("probe.title", "USB probe"),
      m_sub("probe.sub"),
      m_again("probe.again", "Probe again"),
      m_copy("probe.copy", "Copy report"),
      m_scroll("probe.scroll"),
      m_list("probe.list", Gtk::Orientation::VERTICAL, 16) {
    set_margin_top(18);
    auto* top = Gtk::make_managed<W::Box>(W::unregistered, "probe.top", Gtk::Orientation::HORIZONTAL, 12);
    auto* words = Gtk::make_managed<W::Box>(W::unregistered, "probe.words", Gtk::Orientation::VERTICAL, 2);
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
    m_again.signal_clicked().connect([this] { m_sig_probe.emit(); });
    m_copy.signal_clicked().connect([this] { m_sig_copy_all.emit(); });
    m_copy.set_tooltip_text("The whole probe as text, to paste into a message");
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
}

void ProbePage::show(std::vector<model::UsbStorage> found, std::string log, std::string log_note, std::string hint,
                     model::FormatMap formats) {
    m_hint = std::move(hint);
    m_formats = std::move(formats);
    m_found = std::move(found);
    m_log = std::move(log);
    m_log_note = std::move(log_note);
    while (auto* c = m_list.get_first_child()) m_list.remove(*c);

    int bad = 0;
    for (const auto& u : m_found) bad += model::verdict(u).health != model::Health::Works;
    std::string sub;
    if (m_found.empty())
        sub = "No USB sticks or USB drives are plugged in. Plug one in: this page looks again by itself.";
    else
        sub = std::to_string(m_found.size()) + (m_found.size() == 1 ? " USB storage device" : " USB storage devices") +
              (bad == 0 ? ", all working." : ", " + std::to_string(bad) + " not working.") +
              " Every stick Linux has seen is here, even one that never became a drive.";
    if (!m_log_note.empty()) sub += " " + m_log_note;
    m_sub.set_text(sub);
    m_copy.set_sensitive(!m_found.empty() || !model::usb_errors(m_log).empty());

    for (int i = 0; i < int(m_found.size()); ++i) build_card(i);

    // A stick that fails at the plug (a worn USB-C end, say) never becomes a
    // USB device, so it has no card above. The kernel still logged the try.
    if (const auto errs = model::usb_errors(m_log); !errs.empty()) {
        auto* card = Gtk::make_managed<W::Box>(W::unregistered, "probe.errors", Gtk::Orientation::VERTICAL, 8);
        card->add_css_class("card");
        auto* head = Gtk::make_managed<W::Box>(W::unregistered, "probe.errors.head", Gtk::Orientation::HORIZONTAL, 12);
        auto* icon = Gtk::make_managed<W::Image>(W::unregistered, "probe.errors.icon");
        icon->set_from_icon_name("dialog-warning-symbolic");
        icon->set_pixel_size(32);
        head->append(*icon);
        auto* t = label("probe.errors.title", "Plugged in but never answered", "card-title");
        t->set_hexpand(true);
        head->append(*t);
        card->append(*head);
        card->append(*label("probe.errors.explain",
            "Something was plugged in, but it never got as far as saying what it is, so it has no "
            "card above. That is almost always the plug, not the stick's memory: a worn or loose "
            "connector (the USB-C end of a dual A/C stick is the usual one), a cable or adapter, "
            "or a dirty port. If the same stick works through its other end or another port, its "
            "memory is fine and that connector is the fault. These are from since the computer "
            "started; the times say when."));
        if (!m_hint.empty()) {
            auto* h = Gtk::make_managed<W::Label>(W::unregistered, "probe.errors.hint", "");
            h->set_markup("<b>Where:</b> " + Glib::Markup::escape_text(m_hint));
            h->set_xalign(0);
            h->set_wrap(true);
            card->append(*h);
        }
        std::string text;
        for (const auto& l : errs) text += (text.empty() ? "" : "\n") + l;
        auto* ex = Gtk::make_managed<W::Expander>(W::unregistered, "probe.errors.klog",
                                                  "What the kernel said (" + std::to_string(errs.size()) + (errs.size() == 1 ? " line)" : " lines)"));
        auto* kl = label("probe.errors.klog.text", text, "mono");
        kl->set_selectable(true);
        kl->add_css_class("dim");
        kl->set_margin_top(6);
        ex->set_child(*kl);
        ex->set_expanded(true);
        card->append(*ex);
        m_list.append(*card);
    }
}

void ProbePage::build_card(int index) {
    const model::UsbStorage& u = m_found[std::size_t(index)];
    const model::Verdict v = model::verdict(u);
    const std::string nm = "probe.card" + std::to_string(index);

    auto* card = Gtk::make_managed<W::Box>(W::unregistered, nm, Gtk::Orientation::VERTICAL, 8);
    card->add_css_class("card");

    auto* head = Gtk::make_managed<W::Box>(W::unregistered, nm + ".head", Gtk::Orientation::HORIZONTAL, 12);
    auto* icon = Gtk::make_managed<W::Image>(W::unregistered, nm + ".icon");
    icon->set_from_icon_name(v.health == model::Health::Works ? "drive-removable-media-symbolic"
                                                              : "dialog-warning-symbolic");
    icon->set_pixel_size(32);
    head->append(*icon);
    auto* words = Gtk::make_managed<W::Box>(W::unregistered, nm + ".words", Gtk::Orientation::VERTICAL, 2);
    words->set_hexpand(true);
    auto* t = label(nm + ".name", model::usb_title(u), "card-title");
    t->set_wrap(false);
    words->append(*t);
    std::string sub = "USB port " + u.port;
    if (!u.block.empty()) sub += "  ·  /dev/" + u.block;
    if (u.block_size) sub += "  ·  " + model::human_size(u.block_size);
    words->append(*label(nm + ".sub", sub, "card-sub"));
    head->append(*words);
    auto* chip = label(nm + ".chip", v.headline, "status-chip");
    chip->set_wrap(false);
    chip->add_css_class(chip_class(v.health));
    chip->set_valign(Gtk::Align::CENTER);
    head->append(*chip);
    card->append(*head);

    card->append(*label(nm + ".explain", v.explain));
    if (!v.try_next.empty()) {
        auto* tn = Gtk::make_managed<W::Label>(W::unregistered, nm + ".try", "");
        tn->set_markup("<b>Try:</b> " + Glib::Markup::escape_text(v.try_next));
        tn->set_xalign(0);
        tn->set_wrap(true);
        card->append(*tn);
    }
    if (auto n = model::speed_note(u); !n.empty()) card->append(*label(nm + ".speednote", n, "note"));

    auto* facts = Gtk::make_managed<W::Box>(W::unregistered, nm + ".facts", Gtk::Orientation::VERTICAL, 2);
    facts->add_css_class("detail");
    fact(*facts, nm + ".f.id", "USB id", u.vendor_id + ":" + u.product_id);
    fact(*facts, nm + ".f.serial", "Serial", u.serial);
    std::string speed = u.speed_mbps ? model::speed_words(u.speed_mbps) : "unknown";
    if (!u.usb_version.empty()) speed += "  (the stick says USB " + u.usb_version + ")";
    fact(*facts, nm + ".f.speed", "Speed", speed);
    std::string drv = u.driver.empty() ? "none" : u.driver;
    if (u.protocol == "62") drv += " (UAS, the fast protocol)";
    else if (u.protocol == "50") drv += " (bulk-only, the common protocol)";
    fact(*facts, nm + ".f.driver", "Driver", drv);
    std::string disk = u.block.empty() ? "none" : "/dev/" + u.block + ", " + std::to_string(u.block_size) + " bytes";
    if (!u.scsi_model.empty()) disk += "  (it calls itself " + u.scsi_vendor + " " + u.scsi_model + ")";
    fact(*facts, nm + ".f.disk", "Disk", disk);
    if (const auto* f = model::formats_of(m_formats, u.block))
        for (std::size_t k = 0; k < f->size(); ++k)
            fact(*facts, nm + ".f.on" + std::to_string(k), k == 0 ? "On it" : "", (*f)[k]);
    card->append(*facts);

    const auto lines = model::kernel_lines(m_log, u);
    if (!lines.empty()) {
        std::string text;
        for (const auto& l : lines) text += (text.empty() ? "" : "\n") + l;
        auto* ex = Gtk::make_managed<W::Expander>(W::unregistered, nm + ".klog",
                                                  "What the kernel said (" + std::to_string(lines.size()) + (lines.size() == 1 ? " line)" : " lines)"));
        auto* kl = label(nm + ".klog.text", text, "mono");
        kl->set_selectable(true);
        kl->add_css_class("dim");
        kl->set_margin_top(6);
        ex->set_child(*kl);
        // A stick that doesn't work: the evidence is the point, so show it.
        ex->set_expanded(v.health != model::Health::Works);
        card->append(*ex);
    }

    // Capture phase: the selectable labels would otherwise answer a
    // right-click with GTK's own Cut / Copy / Paste menu.
    auto click = Gtk::GestureClick::create();
    click->set_button(3);
    click->set_propagation_phase(Gtk::PropagationPhase::CAPTURE);
    click->signal_pressed().connect([this, index, card, c = click.get()](int, double x, double y) {
        c->set_state(Gtk::EventSequenceState::CLAIMED);
        m_sig_menu.emit(index, *card, x, y);
    });
    card->add_controller(click);
    m_list.append(*card);
}

}  // namespace whip
