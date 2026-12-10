#pragma once
#include "widgets/Widgets.hpp"
#include "model/Drives.hpp"
#include "model/Iso.hpp"

#include <gtkmm/checkbutton.h>
#include <gtkmm/dropdown.h>
#include <gtkmm/progressbar.h>
#include <sigc++/signal.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

// ─────────────────────────────────────────────────────────────────────────────
// IsoPage -- "Write ISO" (s005): make a bootable USB stick from an image.
//
//   1. The image   -- choose a file; what it is (model::read_iso_header).
//   2. Check it    -- a CHECKSUM / SHA256SUMS file next to it is found by
//                     itself, or a sum is pasted; SHA-256 in a worker thread.
//   3. The stick   -- the drives Whip may change that are big enough
//                     (model::iso_refuse); what gets erased; tick to confirm.
//   4. Write       -- UDisks2 opens the WHOLE drive (polkit asks), a worker
//                     copies 4 MiB at a time with progress, speed, time left
//                     and Cancel; then UDisks2 opens it again for reading and
//                     a worker reads it back and compares SHA-256.
//
// The page never touches a disk except through the fds UDisks2 hands it.
// Workers share only a Job (atomics + a result read after `finished`); the
// UI polls it on a timeout, so no GTK call ever happens off the main thread.
// ─────────────────────────────────────────────────────────────────────────────
namespace whip {

class UDisks;

class IsoPage : public widgets::Box {
public:
    explicit IsoPage(std::function<UDisks&()> udisks);
    ~IsoPage() override;

    // A fresh reading of the drives (after every read_drives). Ignored for
    // the drop-down while a write runs (the write re-reads by itself).
    void set_drives(const std::vector<model::Drive>& drives, bool allow_loop);
    // Right-click "Write an ISO to this drive": choose it in the list.
    void preselect(const std::string& drive_path);
    bool busy() const { return bool(m_job); }

    // A write ended (well or not): the drives changed.
    sigc::signal<void()>& signal_done() { return m_sig_done; }

    struct Job;   // shared with the worker threads (IsoPage.cpp)

private:
    enum class Phase { Idle, Hashing, Opening, Writing, Reopening, Verifying };

    void choose_iso();
    void load_iso(const std::string& path);
    void look_for_sum();
    void start_hash();
    void on_sum_edited();
    void show_verdict();
    void show_sum(const std::string& words, const std::string& css);
    void update();                         // what can be pressed, the erase line
    void start_write();
    void opened_for_write(std::string err, int fd);
    void opened_for_read(std::string err, int fd);
    bool tick();                           // the poll: progress, and a finished job
    void job_finished();
    void finish(const std::string& css, const std::string& words);
    void set_phase(Phase p, const std::string& words);
    const model::Drive* chosen() const;

    std::function<UDisks&()> m_udisks;

    // The image.
    std::string    m_iso_path;
    std::string    m_iso_name;     // file name only
    model::IsoInfo m_info;
    std::string    m_expected;     // the maker's sum ("" = none known)
    std::string    m_expected_from;  // "Fedora-...-CHECKSUM" / "pasted"
    std::string    m_file_sum;     // the image's own SHA-256, once hashed
    bool           m_checked_ok = false;

    // The drives that may take it (indices into m_targets for the drop-down).
    std::vector<model::Drive> m_targets;
    std::vector<std::string>  m_refused;     // "sdb: why" for the ones that can't
    bool                      m_allow_loop = false;
    std::string               m_want_path;   // preselect() before the drives came
    std::vector<model::Drive> m_pending;     // a reading that came during a write
    bool                      m_pending_set = false;

    // The run.
    Phase                     m_phase = Phase::Idle;
    std::shared_ptr<Job>      m_job;
    std::thread               m_worker;
    sigc::connection          m_poll;
    std::string               m_drive_block;   // "sdb" while writing
    std::string               m_drive_title;
    std::string               m_written_sum;   // the source's SHA-256, as written
    std::chrono::steady_clock::time_point m_phase_start;

    widgets::Label          m_title;
    widgets::Label          m_sub;
    widgets::ScrolledWindow m_scroll;
    widgets::Box            m_list;

    widgets::Button  m_pick;
    widgets::Label   m_iso_label;
    widgets::Label   m_iso_words;

    widgets::Label   m_sum_words;
    widgets::Entry   m_sum_entry;
    widgets::Button  m_check;

    Gtk::DropDown*   m_drive_list = nullptr;
    widgets::Label   m_drive_words;
    Gtk::CheckButton m_sure;
    widgets::Button  m_write;

    widgets::Label   m_phase_words;
    Gtk::ProgressBar m_bar;
    widgets::Label   m_rate_words;
    widgets::Button  m_cancel;
    widgets::Label   m_result;

    sigc::signal<void()> m_sig_done;
};

}  // namespace whip
