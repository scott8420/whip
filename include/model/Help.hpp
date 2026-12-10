#pragma once
// model/Help.hpp -- what things ARE, in plain words. GTK-free.
//
// The details panel (DetailsPanel) explains whatever is selected: a drive, a
// partition, free space. Every sentence it shows comes from here, so the
// words are tested headless (every filesystem Whip can colour has an
// explanation; every format it offers does too) and stay in one place.
//
// Scott (s002): "some in-depth help and info in a right panel of selection".

#include "model/Drives.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace whip::model {

// One filesystem, explained.
struct FsHelp {
    std::string name;       // "exFAT"
    std::string what;       // one or two sentences: what it is, who made it
    std::string good_for;   // where it shines
    std::string watch_out;  // its limits ("" when none worth saying)
};

// By lsblk's FSTYPE ("ext4", "vfat", "crypto_LUKS", "apfs"...). An unknown
// type gets a generic entry naming it; never empty.
FsHelp fs_help(std::string_view fstype);

// The partition-type words lsblk gives (PARTTYPENAME), explained:
// "EFI System" -> "The firmware starts the computer from here...". "" when
// there is nothing useful to add.
std::string part_type_help(std::string_view parttypename);

// A titled block of facts for the panel: label / value pairs.
struct Fact {
    std::string label;
    std::string value;
};

// The drive's facts, in reading order (model, device, bus, size, table,
// kind of storage, serial...). Empty values are left out.
std::vector<Fact> drive_facts(const Drive& d);
// Plain words about the drive as a whole: what kind of device it is and
// what that means (SSD vs spinning disk, USB, removable, read-only, table).
std::vector<std::string> drive_notes(const Drive& d);

// A slice of the map's facts: device, label, filesystem + version, partition
// type, where it starts and ends, size, used / free, mount points, UUID.
std::vector<Fact> segment_facts(const Drive& d, const Segment& s);
// Plain words about the slice: encrypted? mounted? the system's own? free?
std::vector<std::string> segment_notes(const Drive& d, const Segment& s);

// True when this volume (or anything below it) is part of the running
// system: mounted at /, /boot, /boot/efi, /home, /usr, /var, or active swap.
bool is_system(const Volume& v);
bool is_system(const Drive& d);

// ── Apple Silicon Macs (Asahi / Fedora Asahi Remix) ───────────────────────
// Scott's machine (s002): an Apple SSD shared by macOS and Fedora. The
// internal disk carries Apple's APFS containers (iBootSystemContainer, macOS,
// the Asahi boot stub, RecoveryOSContainer) beside Fedora's EFI, /boot and
// root. Touching Apple's parts can leave the Mac unable to start.

// The drive holds Apple's boot containers (an APFS partition labelled
// iBootSystemContainer or RecoveryOSContainer, or APFS on an APPLE SSD).
bool is_apple_boot_drive(const Drive& d);
// One of the small extra NVMe namespaces Apple's SSD exposes (nvme0n2,
// nvme0n3...): firmware's, never data.
bool is_apple_helper(const Drive& d);
// The big warning for either, or "" when the drive is neither.
std::string apple_warning(const Drive& d);
// What this partition is in the Mac's scheme ("" when not an Apple part).
std::string apple_part_role(const Drive& d, const Volume& v);

}  // namespace whip::model
