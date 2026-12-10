#include "Shell.hpp"
#include "Log.hpp"

#include <gtkmm/eventcontrollerkey.h>
#include <giomm/appinfo.h>
#include <glibmm/convert.h>

// Shell_bindings.cpp -- BINDINGS: what is wired to what. Accelerators are not
// here: App::on_startup wires them from model::shortcut_registry().

namespace whip {

void Shell::bind_actions() {  // bindings
    // ── win.* ───────────────────────────────────────────────────────────────
    add_action("refresh", sigc::mem_fun(*this, &Shell::on_refresh));
    add_action("about", sigc::mem_fun(*this, &Shell::on_about));
    add_action("shortcuts", sigc::mem_fun(*this, &Shell::on_shortcuts));
    add_action("dump-registry", sigc::mem_fun(*this, &Shell::on_dump_registry));
    add_action("quit", [this] { close(); });
    add_action_with_parameter("page", Glib::Variant<Glib::ustring>::variant_type(),
        [this](const Glib::VariantBase& v) {
            on_nav(Glib::VariantBase::cast_dynamic<Glib::Variant<Glib::ustring>>(v).get());
        });
    m_act_undo = add_action("undo", sigc::mem_fun(*this, &Shell::on_undo));
    m_act_redo = add_action("redo", sigc::mem_fun(*this, &Shell::on_redo));
    m_journal.set_on_change([this] { update_undo_ui(); });
    m_fstab_journal.set_on_change([this] {
        update_undo_ui();
        m_fstab.set_note("", "");   // "Saved." is about the file before this step
        fstab_show();
    });

    // ── part.* -- the drive / partition menu ────────────────────────────────
    m_part_actions = Gio::SimpleActionGroup::create();
    m_part_actions->add_action_with_parameter("copy", Glib::Variant<Glib::ustring>::variant_type(),
        [this](const Glib::VariantBase& v) {
            on_part_copy(Glib::VariantBase::cast_dynamic<Glib::Variant<Glib::ustring>>(v).get());
        });
    m_part_actions->add_action("open", sigc::mem_fun(*this, &Shell::on_part_open));
    m_part_actions->add_action("usage", sigc::mem_fun(*this, &Shell::on_usage));
    m_part_actions->add_action("fstab", sigc::mem_fun(*this, &Shell::on_fstab_for_volume));
    m_part_actions->add_action("format", [this] { on_format(m_menu_target.drive); });
    m_part_actions->add_action("iso", [this] { on_write_iso(m_menu_target.drive); });
    m_part_actions->add_action("mount", sigc::mem_fun(*this, &Shell::on_mount));
    m_part_actions->add_action("delete", sigc::mem_fun(*this, &Shell::on_delete_part));
    m_part_actions->add_action("new", sigc::mem_fun(*this, &Shell::on_new_part));
    m_part_actions->add_action("unmount", [this] { on_unmount(false); });
    m_part_actions->add_action("force-unmount", [this] { on_unmount(true); });
    m_part_actions->add_action("fold", [this] {
        m_drives.set_folded(m_menu_target.drive, !m_drives.folded(m_menu_target.drive));
    });
    m_part_actions->add_action("fold-all", [this] { m_drives.fold_all(true); });
    m_part_actions->add_action("unfold-all", [this] { m_drives.fold_all(false); });
    insert_action_group("part", m_part_actions);

    // ── probe.* -- a USB probe card's menu ──────────────────────────────────
    m_probe_actions = Gio::SimpleActionGroup::create();
    m_probe_actions->add_action("copy", [this] { on_probe_copy(m_probe_target); });
    m_probe_actions->add_action("copy-all", [this] { on_probe_copy(-1); });
    m_probe_actions->add_action("drives", [this] { on_nav("drives"); });
    m_probe_actions->add_action("again", sigc::mem_fun(*this, &Shell::on_probe));
    insert_action_group("probe", m_probe_actions);

    // ── health.* -- a Health card's menu ────────────────────────────────────
    m_health_actions = Gio::SimpleActionGroup::create();
    m_health_actions->add_action("copy", [this] { copy_text(m_health.report(m_health_target)); });
    m_health_actions->add_action("copy-all", [this] { copy_text(m_health.report()); });
    m_health_actions->add_action("smartctl", [this] { on_smartctl(m_health_target); });
    m_health_actions->add_action("again", sigc::mem_fun(*this, &Shell::on_health));
    m_health_actions->add_action("drives", [this] { on_nav("drives"); });
    insert_action_group("health", m_health_actions);

    // ── fstab.* -- a Start-up line's menu (s008) ────────────────────────────
    m_fstab_actions = Gio::SimpleActionGroup::create();
    m_fstab_actions->add_action("change", [this] { on_fstab_change(m_fstab_target); });
    m_fstab_actions->add_action("remove", [this] { on_fstab_remove(m_fstab_target); });
    m_fstab_actions->add_action("restore", [this] { on_fstab_restore(m_fstab_target); });
    m_fstab_actions->add_action("mount", [this] { on_fstab_mount(m_fstab_target); });
    m_fstab_actions->add_action("open", [this] {
        if (const auto e = m_fstab_draft.get(m_fstab_target)) {
            try { Gio::AppInfo::launch_default_for_uri(Glib::filename_to_uri(e->dir)); }
            catch (const Glib::Error& err) {
                if (auto lg = log::get(log::Area::Shell)) lg->warn("couldn't open {}: {}", e->dir, err.what());
            }
        }
    });
    m_fstab_actions->add_action("drives", [this] { on_nav("drives"); });
    m_fstab_actions->add_action("copy", [this] {
        auto e = m_fstab_draft.get(m_fstab_target);
        if (!e) e = m_fstab_draft.base_entry(m_fstab_target);
        if (e) copy_text(model::entry_line(*e));
    });
    m_fstab_actions->add_action("copy-all", [this] { copy_text(m_fstab_draft.preview()); });
    insert_action_group("fstab", m_fstab_actions);

    // ── colour.* -- a Colours row's menu ────────────────────────────────────
    m_colour_actions = Gio::SimpleActionGroup::create();
    m_colour_actions->add_action("reset", sigc::mem_fun(*this, &Shell::on_colour_reset));
    m_colour_actions->add_action("copy", sigc::mem_fun(*this, &Shell::on_colour_copy));
    m_colour_actions->add_action("paste", sigc::mem_fun(*this, &Shell::on_colour_paste));
    insert_action_group("colour", m_colour_actions);

    // ── the window's own keys ───────────────────────────────────────────────
    // Ctrl+Z / Ctrl+Shift+Z / Ctrl+Y are heard by the WINDOW in the bubble
    // phase -- only keys nothing else took -- so a text box keeps its own
    // (Cairn s046). The registry carries them as doc-only rows.
    auto keys = Gtk::EventControllerKey::create();
    keys->signal_key_pressed().connect(
        [this](guint keyval, guint, Gdk::ModifierType state) {
            using M = Gdk::ModifierType;
            const auto mods = state & (M::CONTROL_MASK | M::SHIFT_MASK | M::ALT_MASK);
            const auto CTRL = M::CONTROL_MASK, SHIFT = M::SHIFT_MASK;
            const char* act = nullptr;
            if ((keyval == GDK_KEY_z || keyval == GDK_KEY_Z) && mods == CTRL)               act = "win.undo";
            else if ((keyval == GDK_KEY_z || keyval == GDK_KEY_Z) && mods == (CTRL | SHIFT)) act = "win.redo";
            else if ((keyval == GDK_KEY_y || keyval == GDK_KEY_Y) && mods == CTRL)          act = "win.redo";
            if (!act || focus_is_text()) return false;
            activate_action(act);   // the FULL name: "undo" alone would do nothing
            return true;
        },
        false);
    add_controller(keys);
    update_undo_ui();
}

}  // namespace whip
