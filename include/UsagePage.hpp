#pragma once
#include "widgets/Widgets.hpp"
#include "model/Drives.hpp"
#include "model/Theme.hpp"
#include "model/Usage.hpp"

#include <giomm/simpleactiongroup.h>
#include <gtkmm/drawingarea.h>
#include <gtkmm/dropdown.h>
#include <gtkmm/popovermenu.h>
#include <gtkmm/progressbar.h>
#include <sigc++/signal.h>

#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

// ─────────────────────────────────────────────────────────────────────────────
// UsagePage -- "Usage" (s007): what fills a filesystem, as a treemap.
//
// Pick a mounted filesystem, Scan (a worker thread runs model::scan_usage;
// the page polls its progress), and every folder shows as a rectangle sized
// by its space and coloured by the kind of files that fill it (the Theme's
// "usage.*" roles). Click a folder to go in, Up / Backspace to come out; the
// list beside the map names the biggest items with their sizes. Right-click
// a rectangle: Open in Files, Copy path, Go in, Up.
//
// Scans are kept per mount point until the drives change, so switching
// back is instant. Nothing here writes anything.
// ─────────────────────────────────────────────────────────────────────────────
namespace whip {

class UsageMap;

class UsagePage : public widgets::Box {
public:
    explicit UsagePage(const model::Theme& theme);
    ~UsagePage() override;

    // The mounted filesystems to offer (from every drive reading).
    void set_drives(const std::vector<model::Drive>& drives);
    // Show this mount point and scan it if it hasn't been (Drives page:
    // "Show what fills it").
    void show_mount(const std::string& mount);
    void repaint_colours();

    // (text) -- the clipboard is the Shell's.
    sigc::signal<void(std::string)>& signal_copy() { return m_sig_copy; }

    struct Job;

private:
    struct Mount {
        std::string point;       // "/home"
        std::string device;      // "/dev/nvme0n1p6"
        std::string words;       // for the drop-down
        std::uint64_t used = 0;  // the filesystem's own "used"
    };
    void start_scan();
    bool tick();
    void finished();
    void go_in(int child);
    void go_up();
    void show_folder();          // the map, the list, the path, from m_path
    const model::UsageNode* folder() const;
    std::string folder_path() const;
    std::string tile_path(int tile) const;
    void on_menu(int tile, double x, double y);
    const Mount* chosen() const;

    const model::Theme&  m_theme;
    std::vector<Mount>   m_mounts;
    std::map<std::string, std::shared_ptr<model::ScanResult>> m_done;   // by mount point
    std::shared_ptr<model::ScanResult> m_result;   // the one showing
    std::vector<int>     m_path;                   // child indices from the root
    std::string          m_want;                   // show_mount before the list had it

    std::shared_ptr<Job> m_job;
    std::thread          m_worker;
    sigc::connection     m_poll;
    std::string          m_scanning;               // mount point being scanned

    widgets::Label   m_title;
    widgets::Label   m_sub;
    Gtk::DropDown*   m_mount_list = nullptr;
    widgets::Button  m_scan;
    widgets::Button  m_cancel;
    Gtk::ProgressBar m_bar;
    widgets::Label   m_progress;
    widgets::Button  m_up;
    widgets::Label   m_where;
    widgets::Label   m_words;
    UsageMap*        m_map = nullptr;
    widgets::Box     m_side;
    widgets::Label   m_hover;

    Gtk::PopoverMenu                     m_menu;
    Glib::RefPtr<Gio::SimpleActionGroup> m_actions;
    int                                  m_menu_tile = -1;

    sigc::signal<void(std::string)> m_sig_copy;
};

}  // namespace whip
