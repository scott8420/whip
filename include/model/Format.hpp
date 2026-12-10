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
// Whether this format fits this drive ("" = it does, else why not).
std::string too_small(const Drive& d, const FormatChoice& c);

// The label as the filesystem will take it: FAT32 upper-cases and allows no
// " * / : < > ? \ | + , . ; = [ ], exFAT / NTFS refuse the same specials less
// the dot / case rules, ext4 takes anything; all are cut to label_max BYTES
// without splitting a UTF-8 character. Leading / trailing blanks go.
std::string clean_label(const FormatChoice& c, std::string_view label);

struct FormatPlan {
    std::string drive_path;   // "/dev/sdb"
    std::string drive_name;   // "sdb"
    std::string fs;           // a FormatChoice id
    std::string label;        // cleaned
    std::uint64_t size = 0;   // the drive's size
};

FormatPlan make_plan(const Drive& d, const FormatChoice& c, std::string_view label);

// What will be lost, one line per partition (or the whole-disk filesystem):
// "sdb1 -- STICK, exFAT, 1.0 GB used". Empty for an empty drive.
std::vector<std::string> erases(const Drive& d);

// The drive as it will be after the plan runs: an MBR table and one
// partition from 1 MiB to the end, the chosen filesystem and label. For the
// before / after maps.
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
