#pragma once
// model/Drives.hpp -- what is plugged in, as data. GTK-free.
//
// s001 reads the machine through `lsblk -J -b -o <kLsblkColumns>`: the UI side
// runs the command (Shell_helpers.cpp, read_drives) and hands the JSON text
// here, so everything below is a pure function of a string and the selftest
// drives it with fixtures. UDisks2 takes over the reading when the first job
// that WRITES arrives (it is the only door Whip will use to change a disk);
// the shapes here are what both sources fill.
//
//   Volume   one block-device node: a disk, a partition, a LUKS mapping, an
//            LVM volume. Holders nest as children (part -> crypt -> lvm).
//   Drive    a top-level disk plus what only a disk has (model, bus...).
//   Segment  one slice of the drive map: a partition, or free space, or a
//            filesystem on the bare disk. layout() makes them, in disk order.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace whip::model {

// The columns asked for. START is in 512-byte sectors (sysfs units) whatever
// the logical sector size; parse_lsblk turns it into bytes.
inline constexpr const char* kLsblkColumns =
    "NAME,PATH,TYPE,SIZE,START,FSTYPE,FSVER,LABEL,UUID,PARTTYPENAME,PARTLABEL,"
    "MOUNTPOINTS,FSUSED,FSAVAIL,MODEL,SERIAL,TRAN,RM,RO,ROTA,PTTYPE";

struct Volume {
    std::string   name;          // "nvme0n1p2"
    std::string   path;          // "/dev/nvme0n1p2"
    std::string   type;          // disk / part / crypt / lvm / rom / loop ...
    std::string   fstype;        // "ext4", "crypto_LUKS", "" when none
    std::string   fsver;
    std::string   label;
    std::string   uuid;
    std::string   partlabel;
    std::string   parttypename;  // "Linux filesystem", "EFI System"
    std::uint64_t size  = 0;     // bytes
    std::uint64_t start = 0;     // bytes from the disk's start (partitions)
    bool          has_start = false;
    std::vector<std::string>     mounts;   // nulls dropped
    std::optional<std::uint64_t> fsused;   // only while mounted
    std::optional<std::uint64_t> fsavail;
    std::vector<Volume>          children;
};

struct Drive {
    Volume      dev;             // the disk node; partitions are dev.children
    std::string model;
    std::string serial;
    std::string tran;            // nvme / sata / usb / virtio / ""
    std::string pttype;          // gpt / dos / ""
    bool removable  = false;
    bool readonly   = false;
    bool rotational = false;

    // The partitions (type "part"), in disk order.
    std::vector<const Volume*> partitions() const;
};

// lsblk's JSON -> drives. Tolerates both spellings lsblk has used over the
// years (numbers or strings for sizes, true/false or "0"/"1" for flags).
// On a parse failure returns {} and, if `error` is given, says why.
// Bytes that aren't UTF-8 become U+FFFD (lsblk passes labels through raw).
std::string clean_utf8(std::string_view in);
std::vector<Drive> parse_lsblk(std::string_view json, std::string* error = nullptr);

// Whether the drive map shows it: disks and optical drives with a size,
// never zram (swap in RAM). Loop devices only when `loops` (WHIP_SHOW_LOOP=1,
// the test bench: a file posing as a USB stick).
bool shown(const Drive& d, bool loops = false);
// Why a device is NOT shown ("" when it is): logged at every reading, so a
// drive that doesn't appear can be explained from the terminal.
std::string hidden_why(const Drive& d, bool loops = false);

enum class SegKind { Partition, Free, Whole };

struct Segment {
    SegKind        kind = SegKind::Free;
    std::uint64_t  offset = 0;   // bytes
    std::uint64_t  size = 0;     // bytes
    const Volume*  vol = nullptr;   // the partition (Partition) or the disk (Whole)
};

// Gaps this size or smaller are alignment, the partition table or GPT's backup
// copy, not space anyone could use.
inline constexpr std::uint64_t kMinFree = 1024ull * 1024ull;

// The drive map, left to right. No partitions and a filesystem on the disk ->
// one Whole; no partitions and nothing on it -> one Free.
std::vector<Segment> layout(const Drive& d, std::uint64_t min_free = kMinFree);

// ── words ──────────────────────────────────────────────────────────────────
// "500.1 GB", "512 MB", "0 B". Decimal units, as GNOME's Files and Disks show.
std::string human_size(std::uint64_t bytes);
// The drive's heading: its model, else "Disk"/"Optical drive"; never empty.
std::string drive_title(const Drive& d);
// "NVMe", "USB", "SATA"... ; "" when unknown.
std::string bus_label(std::string_view tran);
// "GPT", "MBR", "No partition table".
std::string table_label(std::string_view pttype);

// What a segment holds, looking through LUKS / LVM when there is exactly one
// way down: the innermost volume that carries a filesystem (or the volume
// itself). Never null for a non-null argument.
const Volume* innermost(const Volume* v);
// The first mount point at or below v; "" when nothing is mounted.
std::string mount_point(const Volume& v);
// The drive-map colour key for a volume: "ext4", "btrfs", "xfs", "vfat",
// "ntfs", "exfat", "f2fs", "apfs", "swap", "luks", "lvm", "iso", "other". (Free space is "free".)
std::string colour_key(const Volume& v);

}  // namespace whip::model
