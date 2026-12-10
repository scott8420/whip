#pragma once
#include "widgets/Widgets.hpp"
#include "model/Format.hpp"
#include "model/Theme.hpp"

#include <gtkmm/checkbutton.h>
#include <gtkmm/dropdown.h>
#include <gtkmm/spinbutton.h>
#include <gtkmm/togglebutton.h>
#include <gtkmm/window.h>
#include <sigc++/signal.h>

#include <map>
#include <memory>
#include <string>
#include <vector>

// ─────────────────────────────────────────────────────────────────────────────
// FormatDialog -- format a removable drive, in three states (Cairn's look
// PageStates: start / running / results):
//
//   choose   the drive, its map NOW, the formats (each explained, the ones
//            this machine can't make greyed with the package to install), a
//            label, the map AFTER, what will be erased, and a tick-box
//            ("I understand...") that must be ticked before Format lights.
//            s004: a second mode, "Split into partitions": rows of size /
//            format / label (up to model::kMaxSplitParts), MBR or GPT, the
//            same AFTER map, erase list and tick-box.
//   running  the steps (model::steps), each ticked as UDisks2 finishes it.
//   results  done, or UDisks2's own words for what went wrong.
//
// Transient, built per use (not a singleton): each drive gets a fresh one, so
// nothing from the last drive lingers. Named children are unregistered.
// signal_done fires once when the job ends either way, so the Shell re-reads.
// ─────────────────────────────────────────────────────────────────────────────
namespace whip {

class DiskMap;
class UDisks;

class FormatDialog : public Gtk::Window {
public:
    FormatDialog(Gtk::Window& parent, const model::Theme& theme, UDisks& udisks, model::Drive drive);
    ~FormatDialog() override;

    sigc::signal<void()>& signal_done() { return m_sig_done; }

private:
    void build_choose();
    void build_running();
    void build_results();
    void update();                 // the plan from the choices: after-map, Format button
    void build_split(Gtk::Box& into);   // the split editor (hidden in one-partition mode)
    void rebuild_rows();           // m_specs -> one row of widgets each
    void set_mode(bool split);
    void start(bool force = false);          // choose -> running (force: force unmount)
    void finish(const std::string& error, int failed_step);   // running -> results

    const model::Theme& m_theme;
    UDisks&             m_udisks;
    model::Drive        m_before;
    model::Drive        m_after;
    model::FormatPlan   m_plan;
    std::string         m_fs = "exfat";
    std::map<std::string, std::string> m_unavailable;   // id -> why
    bool                m_running = false;

    widgets::Stack  m_stack;
    DiskMap*        m_after_map = nullptr;
    Gtk::Entry*     m_label = nullptr;
    Gtk::Label*     m_label_note = nullptr;
    Gtk::CheckButton* m_sure = nullptr;
    Gtk::Button*    m_go = nullptr;
    std::map<std::string, Gtk::CheckButton*> m_radios;
    std::map<std::string, Gtk::Label*>       m_avail;
    std::vector<Gtk::Label*> m_step_labels;
    Gtk::Label*     m_steps_preview = nullptr;

    // ── split mode (s004) ──────────────────────────────────────────────────
    struct Row {
        Gtk::SpinButton* size = nullptr;
        Gtk::CheckButton* rest = nullptr;
        Gtk::DropDown*   fs = nullptr;
        Gtk::Entry*      label = nullptr;
        Gtk::Label*      problem = nullptr;
    };
    bool                         m_split = false;
    bool                         m_table_auto = true;   // follow suggest_table until the user picks
    bool                         m_building = false;    // rebuild_rows in progress: ignore signals
    std::vector<model::PartSpec> m_specs;
    std::vector<Row>             m_rows;
    Gtk::Box*        m_one_box = nullptr;
    Gtk::Box*        m_split_box = nullptr;
    Gtk::Box*        m_rows_box = nullptr;
    Gtk::DropDown*   m_table = nullptr;
    Gtk::Label*      m_split_note = nullptr;
    Gtk::Button*     m_add = nullptr;
    Gtk::ToggleButton* m_mode_one = nullptr;
    Gtk::ToggleButton* m_mode_split = nullptr;
    Gtk::Label*     m_result_title = nullptr;
    Gtk::Label*     m_result_body = nullptr;
    Gtk::Label*     m_result_warn = nullptr;   // the force-unmount warning, only after a failed unmount
    Gtk::Button*    m_retry = nullptr;         // "Try again" after a failed unmount
    Gtk::Button*    m_force = nullptr;         // "Force unmount and format"

    sigc::signal<void()> m_sig_done;
};

}  // namespace whip
