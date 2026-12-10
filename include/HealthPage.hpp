#pragma once
#include "widgets/Widgets.hpp"
#include "model/Drives.hpp"
#include "model/Smart.hpp"

#include <sigc++/signal.h>

#include <map>
#include <string>
#include <vector>

// ─────────────────────────────────────────────────────────────────────────────
// HealthPage -- "Health" (s006). One card per drive: a verdict chip (Good /
// Keep an eye on it / Failing / No health record), the verdict in plain
// words, each problem in a sentence, the numbers worth knowing (hours on,
// life used, written, temperature...), and "Read with smartctl…" for a
// deeper look.
//
// The page reads nothing itself. The Shell reads UDisks2 (or smartctl, or a
// fixture folder) and calls set_health(); buttons and right-click are
// reported upward, the same split as the probe.
// ─────────────────────────────────────────────────────────────────────────────
namespace whip {

class HealthPage : public widgets::Box {
public:
    HealthPage();

    // The drives to show (the Shell leaves out zram and, off the bench, loops).
    void set_drives(std::vector<model::Drive> drives);
    // A reading arrived. smartctl's is kept over UDisks2's when it has a record.
    void set_health(const std::string& path, model::SmartData s);
    // smartctl is running for this drive ("" = none).
    void set_busy(const std::string& path, const std::string& words);

    const std::vector<model::Drive>& drives() const { return m_drives; }
    // The best reading for a drive, or null while none has arrived.
    const model::SmartData* health(const std::string& path) const;
    std::string report() const;                       // every drive, for Copy report
    std::string report(const std::string& path) const;

    sigc::signal<void()>& signal_read_again() { return m_sig_again; }
    sigc::signal<void()>& signal_copy_all() { return m_sig_copy_all; }
    sigc::signal<void(std::string)>& signal_smartctl() { return m_sig_smartctl; }
    // (drive path, widget to aim at, x, y)
    sigc::signal<void(std::string, Gtk::Widget&, double, double)>& signal_menu() { return m_sig_menu; }

private:
    void rebuild();
    void build_card(int index);

    std::vector<model::Drive>                  m_drives;
    std::map<std::string, model::SmartData>    m_udisks;     // by device path
    std::map<std::string, model::SmartData>    m_smartctl;
    std::map<std::string, std::string>         m_busy;

    widgets::Label          m_title;
    widgets::Label          m_sub;
    widgets::Button         m_again;
    widgets::Button         m_copy;
    widgets::ScrolledWindow m_scroll;
    widgets::Box            m_list;

    sigc::signal<void()>                                         m_sig_again;
    sigc::signal<void()>                                         m_sig_copy_all;
    sigc::signal<void(std::string)>                              m_sig_smartctl;
    sigc::signal<void(std::string, Gtk::Widget&, double, double)> m_sig_menu;
};

}  // namespace whip
