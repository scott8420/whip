#pragma once
#include "model/Format.hpp"
#include "model/Smart.hpp"
#include "model/Fstab.hpp"

#include <giomm/dbusconnection.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

// ─────────────────────────────────────────────────────────────────────────────
// UDisks -- the ONE door Whip uses to change a disk: org.freedesktop.UDisks2
// on the system bus. UDisks does the privileged part (polkit asks for the
// password when it must; Whip never runs as root), the locking, and telling
// the kernel to re-read the table.
//
// Every call is asynchronous (the window keeps painting during a 2-minute
// mkfs.ntfs) and carries ALLOW_INTERACTIVE_AUTHORIZATION so polkit can ask.
// A job is a list of calls run one after another; the first failure stops it
// and is reported in UDisks' own words.
// ─────────────────────────────────────────────────────────────────────────────
namespace whip {

class UDisks {
public:
    // (available, the program missing when not) -- Manager.CanFormat.
    using CanFormatDone = std::function<void(bool, std::string)>;
    // A step began (its index in model::steps()).
    using StepBegun = std::function<void(int)>;
    // The job ended: "" = success, else what went wrong and the index of
    // the call that failed (-1 on success), so a caller can tell "the
    // unmount failed, nothing was touched" from "the table write failed".
    using JobDone = std::function<void(std::string, int)>;
    // Mount ended: (error or "", where it was mounted).
    using MountDone = std::function<void(std::string, std::string)>;
    // A device opened for Whip by UDisks (polkit asked): (error or "", fd).
    // The fd is the caller's to close.
    using OpenDone = std::function<void(std::string, int)>;
    // s006: a drive's health record as UDisks2 has it (never asks a password).
    using HealthDone = std::function<void(model::SmartData)>;

    UDisks();
    ~UDisks();

    bool connected() const { return bool(m_bus); }
    const std::string& why_not() const { return m_error; }

    void can_format(const std::string& type, CanFormatDone done);

    // Call `changed` whenever UDisks2 says something changed: a drive or a
    // partition came or went (ObjectManager InterfacesAdded / Removed), or a
    // property did (a mount, a label, a medium). Many signals arrive per
    // plug-in; the caller debounces. False when there is no UDisks2.
    bool watch(std::function<void()> changed);

    // Unmount what is mounted, write a new MBR table, make one partition
    // filling the drive with the plan's filesystem. The steps match
    // model::steps(d, plan), in order.
    // `force`: unmount with UDisks' force option (Linux's lazy unmount:
    // the filesystem goes now, programs holding it lose it).
    void format_drive(const model::Drive& d, const model::FormatPlan& plan,
                      StepBegun begun, JobDone done, bool force = false);

    // s003c: one filesystem, by its block name ("sda1").
    void mount(const std::string& block, MountDone done);
    void unmount(const std::string& block, bool force, JobDone done);

    // s004: one partition at a time. `mounted`: block names to unmount
    // first (read fresh by the caller). Delete tears down LUKS / LVM on it.
    void delete_partition(const std::string& block, const std::vector<std::string>& mounted, JobDone done);
    void create_partition(const std::string& drive_block, const std::string& table,
                          const model::PlannedPart& pp, JobDone done);

    // s005: the whole drive as a file, for writing an ISO and reading it
    // back. `mounted`: block names to unmount first (read fresh by the
    // caller). Write: Block.OpenForRestore (exclusive, synchronous).
    // Read: Block.OpenDevice("r", O_DIRECT) so the read-back comes from the
    // stick, not the page cache; OpenForBackup if that is refused.
    void open_for_write(const std::string& drive_block, const std::vector<std::string>& mounted, OpenDone done);
    void open_for_read(const std::string& drive_block, OpenDone done);

    // s006: Block.Drive -> the drive object; then Drive.Ata's properties, or
    // NVMe.Controller's properties + SmartGetAttributes. No record ->
    // available = false with UDisks2's reason.
    void read_health(const std::string& block, HealthDone done);

    // s008: Save on the Start-up page. One call per change, in the order
    // given (model::FstabDraft::changes: removes, updates, adds):
    // Block.RemoveConfigurationItem / UpdateConfigurationItem /
    // AddConfigurationItem with an ('fstab', {...}) item. `blocks[i]` is the
    // block object to call change i on -- any will do (UDisks finds the line
    // by its six fields), so the caller names the entry's own drive when it is
    // plugged in, else any drive. polkit asks once (modify-system-configuration).
    void fstab_apply(const std::vector<model::FstabDraft::Change>& changes,
                     const std::vector<std::string>& blocks, StepBegun begun, JobDone done);

private:
    void health_from_drive(const std::string& drive_path, HealthDone done);
    void open_fd(const std::string& block, const std::string& method,
                 Glib::VariantContainerBase args, OpenDone done);

    struct Call {
        std::string path, iface, method;
        Glib::VariantContainerBase args;
    };
    void run(std::shared_ptr<std::vector<Call>> calls, std::size_t i,
             StepBegun begun, JobDone done);

    Glib::RefPtr<Gio::DBus::Connection> m_bus;
    std::vector<guint>                  m_subs;
    std::string                         m_error;
};

}  // namespace whip
