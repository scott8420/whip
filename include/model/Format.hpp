#pragma once
// model/Format.hpp -- formatting a whole removable drive, as data. GTK-free.
//
// Scott (s002): "if i put a usb-c jump drive in can we format it? and in what
// formats? with explanations."
//
// A format is a PLAN first: which drive, which format, which label. The plan
// is checked (refuse(), clean_label()), shown (preview() -- the drive as it
// will be, drawn by the same DiskMap -- and erases(), what will be lost), and
// only then handed to UDisks2 (UDisks.cpp) as the steps in steps(). Nothing
// here touches a disk.
//
// What "format" means here: a new MBR partition table and ONE partition that
// fills the drive, with the chosen filesystem. MBR, not GPT, because it is
// what every camera, TV, car stereo and older PC can read from a stick.
//
// Undo: formatting can't be undone -- the old data is gone. Whip says so in
// the confirm step instead of pretending (RULES: "undo for everything" stops
// at the disk; a job that touched one is undone by another job, previewed,
// and there is no job that brings back erased files).

#include "model/Drives.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace whip::model {

enum class FsKind { ExFat, Fat32, Ntfs, Ext4, Btrfs, Xfs, F2fs };

struct FormatChoice {
    FsKind      kind;
    std::string id;           // "exfat" -- also the UDisks2 type and lsblk FSTYPE
    std::string title;        // "exFAT"
    std::string tagline;      // one line: who it is for
    std::string works_with;   // "Windows, macOS, Linux, ..."
    std::string explain;      // two or three sentences
    std::string limits;       // the catch
    std::string mbr_type;     // MBR partition type: "0x07"
    std::string program;      // the mkfs it needs: "mkfs.exfat"
    std::string fedora_pkg;   // where that comes from on Fedora: "exfatprogs"
    int         label_max;    // bytes the label may hold
    std::uint64_t min_size = 0;   // smallest partition mkfs accepts
    bool        recommended = false;
};

// In the order the dialog shows them: the ones every computer reads first
// (exFAT recommended), then the Linux ones, oldest to newest. Not offered:
// bcachefs (out of the mainline kernel since 6.17), ReiserFS (removed).
const std::vector<FormatChoice>& format_choices();
const FormatChoice* find_choice(std::string_view id);

// Why this drive must not be formatted, or "" when it may be. Refused: the
// system's drive, read-only drives, optical drives, drives that are neither
// removable nor USB (internal disks wait for the partition editor), and
// anything with no size, and a drive smaller than the format can hold
// (XFS needs 300 MB, Btrfs 114 MB). `allow_loop`: a loop device counts as removable
// (Whip's test bench, WHIP_SHOW_LOOP=1).
std::string refuse(const Drive& d, bool allow_loop = false);
// What the running kernel can mount (s004a: Scott's F2FS partition was
// made fine but Fedora Asahi can't mount it). Gathered by the UI side
// (sysconf, /proc/filesystems, /lib/modules/<release>/), judged here.
struct KernelInfo {
    long page_size = 4096;                 // sysconf(_SC_PAGESIZE): 16384 on Apple Silicon (Asahi)
    std::vector<std::string> loaded;       // /proc/filesystems names
    std::vector<std::string> modules;      // fs module names available (modules.builtin + kernel/fs/*)
    bool modules_known = false;            // false: don't judge by modules
};
std::vector<std::string> parse_proc_filesystems(std::string_view text);
// Why this kernel can't mount this format, in plain words, or "".
std::string kernel_blocker(const FormatChoice& c, const KernelInfo& k);

// Whether this format fits this drive ("" = it does, else why not).
std::string too_small(const Drive& d, const FormatChoice& c);

// The label as the filesystem will take it: FAT32 upper-cases and allows no
// " * / : < > ? \ | + , . ; = [ ], exFAT / NTFS refuse the same specials less
// the dot / case rules, ext4 takes anything; all are cut to label_max BYTES
// without splitting a UTF-8 character. Leading / trailing blanks go.
std::string clean_label(const FormatChoice& c, std::string_view label);

// s004 (Scott: split a stick into several partitions): a plan is a table
// and a list of partitions, laid out from 1 MiB in order. One partition of
// size 0 ("the rest") is the s002 format.
struct PartSpec {
    std::string   fs;          // a FormatChoice id
    std::string   label;       // as typed; make_split_plan cleans it
    std::uint64_t size = 0;    // bytes; 0 = the rest of the drive (last row only)
};

struct PlannedPart {
    std::string   fs;
    std::string   label;       // cleaned for its filesystem
    std::uint64_t offset = 0;  // bytes from the drive's start, MiB-aligned
    std::uint64_t size = 0;    // bytes, MiB-aligned; 0 in UDisks terms = "as big as fits"
    bool          rest = false;
};

struct FormatPlan {
    std::string drive_path;   // "/dev/sdb"
    std::string drive_name;   // "sdb"
    std::string fs;           // the first partition's FormatChoice id (one-partition words)
    std::string label;        // the first partition's label, cleaned
    std::uint64_t size = 0;   // the drive's size
    std::string table = "dos";          // "dos" (MBR) or "gpt"
    std::vector<PlannedPart> parts;     // in disk order
};

FormatPlan make_plan(const Drive& d, const FormatChoice& c, std::string_view label);

// The most partitions the split editor offers (MBR holds 4 without tricks;
// GPT holds 128, but a stick with more than 8 is a mistake waiting).
inline constexpr int kMaxSplitParts = 8;
// Room the partitions can use: the drive less 1 MiB in front (alignment, the
// table) and, for GPT, 1 MiB at the end (its backup copy).
std::uint64_t usable_bytes(const Drive& d, std::string_view table);
// The table to suggest for this many partitions: MBR up to 4 (every camera,
// TV and old PC reads it), GPT above (Windows 10+, macOS and Linux read it).
std::string suggest_table(std::size_t parts);

FormatPlan make_split_plan(const Drive& d, std::string_view table, const std::vector<PartSpec>& specs);
// What is wrong with the plan, as (row, words); row -1 = the plan as a whole.
// Empty = ready.
std::vector<std::pair<int, std::string>> split_problems(const Drive& d, const FormatPlan& p);
// The GPT partition type for a format: Microsoft basic data for the formats
// Windows and macOS read, Linux filesystem for the rest.
std::string gpt_type(const FormatChoice& c);

// What will be lost, one line per partition (or the whole-disk filesystem):
// "sdb1 -- STICK, exFAT, 1.0 GB used". Empty for an empty drive.
std::vector<std::string> erases(const Drive& d);
// One erases() line for one partition: "sdb2 -- Photos, exFAT, 3.1 GB used".
std::string erase_line(const Volume& v);

// ── one partition at a time (s004) ────────────────────────────────────────
// Why a new partition can't go in this free space, or "": the drive must be
// one Whip may change (refuse()), have a table, have room in it (MBR: 4),
// and the space must hold at least 16 MiB.
std::string new_part_refuse(const Drive& d, const Segment& free, bool allow_loop = false);
// The partition a spec makes in that free space: offset rounded up to MiB;
// size 0 = all of it.
PlannedPart plan_new_part(const Drive& d, const Segment& free, const PartSpec& spec);
// What is wrong with it ("" = fine).
std::string new_part_problem(const Drive& d, const Segment& free, const PlannedPart& pp);
// Why this partition can't be deleted, or "".
std::string delete_refuse(const Drive& d, const Segment& s, bool allow_loop = false);

// The drive as it will be after the plan runs: the table and every planned
// partition with its filesystem and label. For the before / after maps.
Drive preview(const Drive& d, const FormatPlan& p);

// The steps, in words, in the order UDisks.cpp runs them (shown while it runs).
std::vector<std::string> steps(const Drive& d, const FormatPlan& p);

// The UDisks2 object path for a block device name: /org/freedesktop/UDisks2/
// block_devices/<name>, with every byte outside [A-Za-z0-9] written _xx
// (udisks_safe_append_to_object_path).
std::string udisks_block_path(std::string_view name);

// The mounted filesystems on the drive (paths), deepest first -- unmounted
// one by one before the drive is wiped.
std::vector<std::string> mounted_volumes(const Drive& d);

// Every mount point at or under `v` (its children too), and every device
// path there: what model::find_holders looks for when an unmount fails.
std::vector<std::string> mount_points_under(const Volume& v);
// The filesystem a partition row would mount: innermost(v) when it holds a
// filesystem Linux can mount (not swap, a locked LUKS or an LVM member).
const Volume* mountable(const Volume* v);
std::vector<std::string> device_paths_under(const Volume& v);

}  // namespace whip::model
