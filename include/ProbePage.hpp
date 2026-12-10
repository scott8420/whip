#pragma once
#include "widgets/Widgets.hpp"
#include "model/Probe.hpp"

#include <sigc++/signal.h>

#include <string>
#include <vector>

// ─────────────────────────────────────────────────────────────────────────────
// ProbePage -- the USB probe (s003). One card per USB storage device the
// kernel has seen, whether or not it became a drive: what it is, a verdict
// chip (Works / No disk appeared / Disk with no space / No driver), the
// verdict in plain words, what to try, the facts (port, ids, speed, driver,
// disk), and the kernel's own lines about it in an expander.
//
// The page reads nothing itself. The Shell probes (model::probe_usb + the
// kernel log) and calls show(); "Probe again" and right-click -> Copy are
// reported upward, the same split as the Drives page.
// ─────────────────────────────────────────────────────────────────────────────
namespace whip {

class ProbePage : public widgets::Box {
public:
    ProbePage();

    // `log` is the kernel log text; `log_note` says why it is missing ("" when read).
    // `hint`: model::error_hint for the "never answered" card ("" for none).
    // `formats`: what is on each working stick (model::format_lines), from the Drives reading.
    void show(std::vector<model::UsbStorage> found, std::string log, std::string log_note, std::string hint,
              model::FormatMap formats);

    const std::vector<model::UsbStorage>& found() const { return m_found; }
    const std::string& log() const { return m_log; }
    const std::string& log_note() const { return m_log_note; }
    const std::string& hint() const { return m_hint; }
    const model::FormatMap& formats() const { return m_formats; }

    sigc::signal<void()>& signal_probe() { return m_sig_probe; }
    sigc::signal<void()>& signal_copy_all() { return m_sig_copy_all; }
    // (device index, widget to aim at, x, y)
    sigc::signal<void(int, Gtk::Widget&, double, double)>& signal_menu() { return m_sig_menu; }

private:
    void build_card(int index);

    std::vector<model::UsbStorage> m_found;
    std::string                    m_log;
    std::string                    m_log_note;
    std::string                    m_hint;
    model::FormatMap               m_formats;

    widgets::Label          m_title;
    widgets::Label          m_sub;
    widgets::Button         m_again;
    widgets::Button         m_copy;
    widgets::ScrolledWindow m_scroll;
    widgets::Box            m_list;

    sigc::signal<void()>                                 m_sig_probe;
    sigc::signal<void()>                                 m_sig_copy_all;
    sigc::signal<void(int, Gtk::Widget&, double, double)> m_sig_menu;
};

}  // namespace whip
