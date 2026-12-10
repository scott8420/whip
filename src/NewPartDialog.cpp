#include "NewPartDialog.hpp"
#include "DiskMap.hpp"
#include "Look.hpp"
#include "Lsblk.hpp"

#include <gtkmm/eventcontrollerkey.h>
#include <gtkmm/headerbar.h>
#include <gtkmm/stringlist.h>

namespace whip {

namespace {
namespace W = widgets;
constexpr double kGB = 1000.0 * 1000.0 * 1000.0;

Gtk::Label* text(const std::string& name, const std::string& t, const char* cls = nullptr) {
    auto* l = Gtk::make_managed<W::Label>(W::unregistered, name, t);
    l->set_xalign(0);
    l->set_wrap(true);
    l->set_max_width_chars(60);
    if (cls) l->add_css_class(cls);
    return l;
}
}  // namespace

NewPartDialog::NewPartDialog(Gtk::Window& parent, const model::Theme& theme, model::Drive drive,
                             model::Segment free)
    : m_theme(theme), m_drive(std::move(drive)), m_free(free) {
    m_free.vol = nullptr;
    set_name("newpart.window");
    set_title("New partition");
    set_transient_for(parent);
    set_modal(true);
    set_default_size(620, -1);
    if (look::enabled()) {
        add_css_class("look");
        add_css_class("page-drives");
        add_css_class("tint-sky");
    }
    set_titlebar(*Gtk::make_managed<Gtk::HeaderBar>());

    auto* page = Gtk::make_managed<W::Box>(W::unregistered, "newpart.page", Gtk::Orientation::VERTICAL, 10);
    page->set_margin(24);
    page->append(*text("newpart.title", "New partition", "hero-title"));
    page->append(*text("newpart.sub", model::drive_title(m_drive) + "  ·  " + m_drive.dev.path + "  ·  " +
                                          model::human_size(m_free.size) + " free here", "hero-sub"));

    auto* line = Gtk::make_managed<W::Box>(W::unregistered, "newpart.line", Gtk::Orientation::HORIZONTAL, 8);
    m_size = Gtk::make_managed<Gtk::SpinButton>(
        Gtk::Adjustment::create(double(m_free.size) / kGB, 0.016, double(m_free.size) / kGB, 0.1, 1.0), 1, 2);
    m_size->set_name("newpart.size");
    m_size->set_width_chars(7);
    m_size->set_sensitive(false);
    m_size->signal_value_changed().connect([this] { update(); });
    line->append(*m_size);
    line->append(*text("newpart.gb", "GB", "dim"));
    m_all = Gtk::make_managed<Gtk::CheckButton>("all of it");
    m_all->set_name("newpart.all");
    m_all->set_active(true);
    m_all->signal_toggled().connect([this] { m_size->set_sensitive(!m_all->get_active()); update(); });
    line->append(*m_all);
    std::vector<Glib::ustring> titles;
    for (const auto& c : model::format_choices()) titles.push_back(c.title);
    m_fs = Gtk::make_managed<Gtk::DropDown>(Gtk::StringList::create(titles));
    m_fs->set_name("newpart.fs");
    m_fs->property_selected().signal_changed().connect([this] { update(); });
    line->append(*m_fs);
    m_label = Gtk::make_managed<Gtk::Entry>();
    m_label->set_name("newpart.label");
    m_label->set_placeholder_text("Name");
    m_label->set_hexpand(true);
    m_label->signal_changed().connect([this] { update(); });
    line->append(*m_label);
    page->append(*line);

    m_note = text("newpart.note", "", "dim");
    page->append(*m_note);
    page->append(*text("newpart.after", "After", "accent-text"));
    m_map = Gtk::make_managed<DiskMap>(m_theme);
    m_map->set_can_target(false);
    page->append(*m_map);
    page->append(*text("newpart.undo",
        "Nothing on the drive is erased: this only uses free space. Ctrl+Z can't take it back; "
        "right-click the new partition and Delete it to undo.", "dim"));

    auto* bar = Gtk::make_managed<W::Box>(W::unregistered, "newpart.bar", Gtk::Orientation::HORIZONTAL, 12);
    bar->set_halign(Gtk::Align::END);
    auto* cancel = Gtk::make_managed<W::Button>(W::unregistered, "newpart.cancel", "Cancel");
    cancel->add_css_class("ghost");
    cancel->signal_clicked().connect([this] { close(); });
    bar->append(*cancel);
    m_go = Gtk::make_managed<W::Button>(W::unregistered, "newpart.go", "Create");
    m_go->add_css_class("act");
    m_go->signal_clicked().connect([this] {
        m_sig_create.emit(m_pp);
        close();
    });
    bar->append(*m_go);
    page->append(*bar);
    set_child(*page);

    auto keys = Gtk::EventControllerKey::create();
    keys->signal_key_pressed().connect([this](guint k, guint, Gdk::ModifierType) {
        if (k == GDK_KEY_Escape) { close(); return true; }
        return false;
    }, false);
    add_controller(keys);
    update();
}

void NewPartDialog::update() {
    if (!m_fs || !m_map) return;
    const auto& ch = model::format_choices();
    const guint k = m_fs->get_selected();
    model::PartSpec spec{k < ch.size() ? ch[k].id : "exfat", m_label->get_text(),
                         m_all->get_active() ? 0 : std::uint64_t(m_size->get_value() * kGB)};
    m_pp = model::plan_new_part(m_drive, m_free, spec);
    std::string problem = model::new_part_problem(m_drive, m_free, m_pp);
    if (problem.empty() && k < ch.size()) {
        static const model::KernelInfo kernel = read_kernel_info();
        problem = model::kernel_blocker(ch[k], kernel);
    }
    if (problem.empty()) {
        m_note->set_text(model::human_size(m_pp.size) + " " + (k < ch.size() ? ch[k].title : "") +
                         (m_pp.label.empty() ? std::string{} : ", named “" + m_pp.label + "”"));
        m_note->remove_css_class("stop");
    } else {
        m_note->set_text(problem);
        m_note->add_css_class("stop");
    }
    m_go->set_sensitive(problem.empty());

    // The map after: the drive plus this partition.
    m_after = m_drive;
    model::Volume v;
    const bool digit = !m_drive.dev.name.empty() && std::isdigit(static_cast<unsigned char>(m_drive.dev.name.back()));
    v.name = m_drive.dev.name + (digit ? "p" : "") + "?";
    v.path = "/dev/" + v.name;
    v.type = "part";
    v.fstype = m_pp.fs;
    v.label = m_pp.label.empty() ? "new" : m_pp.label;
    v.start = m_pp.offset;
    v.has_start = true;
    v.size = m_pp.size;
    m_after.dev.children.push_back(v);
    m_map->set_drive(&m_after);
}

}  // namespace whip
