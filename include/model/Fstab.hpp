#pragma once
// model/Fstab.hpp -- /etc/fstab as data, in plain words, and the draft the
// Start-up page edits. GTK-free; the selftest drives all of it.
//
// ── how a change reaches the file (s008) ────────────────────────────────────
// Whip never writes /etc/fstab itself. Edits go into a DRAFT (FstabDraft,
// an undo store: every add / change / remove is one Ctrl+Z step), and Save
// hands UDisks2 the difference, one call per entry:
//     removed  -> Block.RemoveConfigurationItem(old)
//     changed  -> Block.UpdateConfigurationItem(old, new)
//     added    -> Block.AddConfigurationItem(new)
// UDisks does the privileged write (polkit: modify-system-configuration),
// keeps the comments and blank lines, and finds a line by ALL SIX fields.
// What it does to the file, measured on udisks 2.10 (s008 bench):
//   * an update is "remove the old line, append the new one": the line moves
//     to the end. systemd orders mounts by path, not by line, so /boot/efi
//     after /boot still works -- preview() shows the file exactly so.
//   * a line with fewer than six fields (no freq / passno) is never found:
//     UDisks can't change or remove it. Such a line is shown, but locked.
//   * fields are passed unescaped ("/mnt/my data") and written escaped
//     ("/mnt/my\040data"); parse_fstab unescapes the same way.
// ─────────────────────────────────────────────────────────────────────────────

#include "model/Drives.hpp"

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace whip::model {

struct FstabEntry {
    std::string spec;     // what to mount: "UUID=...", "LABEL=...", "/dev/sda1", "tmpfs"
    std::string dir;      // where: "/", "/mnt/data", "none" (swap)
    std::string type;     // "btrfs", "vfat", "swap", "auto"...
    std::string opts;     // "defaults,nofail"
    int         freq = 0;
    int         passno = 0;
    int         fields = 6;    // how many fields the line had (6 when written by Whip)
    double      order = 0;     // its place in the file; putting a value back puts it there
    bool operator==(const FstabEntry&) const = default;
};

// Only the six fields (not order, not fields): "the same line".
bool same_line(const FstabEntry& a, const FstabEntry& b);

// One line of the file: an entry (`entry` >= 0, its index in entries) or
// anything else kept as it was (a comment, a blank, a line that didn't parse).
struct FstabFile {
    std::vector<std::string> lines;
    std::vector<int>         line_entry;   // per line: index into entries, or -1
    std::vector<FstabEntry>  entries;
    std::vector<int>         bad_lines;    // 1-based line numbers that aren't entries or comments
};

// fstab (and /proc/self/mounts, the same format). Octal escapes (\040 space,
// \011 tab, \012 newline, \134 backslash) are undone.
FstabFile   parse_fstab(std::string_view text);
std::string fstab_unescape(std::string_view s);
std::string fstab_escape(std::string_view s);
// The line as UDisks writes it: escaped fields, one space apart, six fields.
std::string entry_line(const FstabEntry& e);

// ── options ─────────────────────────────────────────────────────────────────
std::vector<std::string> split_opts(std::string_view opts);
bool        has_opt(std::string_view opts, std::string_view name);   // "nofail", or "x-systemd.device-timeout" for key=value
std::string opt_value(std::string_view opts, std::string_view key);   // "" when absent
// Add (on) or take out (off) a flag; set_opt_value with "" takes the key out.
// "defaults" stays first when present; an empty list becomes "defaults".
std::string set_opt(std::string_view opts, std::string_view name, bool on);
std::string set_opt_value(std::string_view opts, std::string_view key, std::string_view value);
// One option in plain words ("nofail" -> "Start-up carries on if it's
// missing"); "" for options that need no words ("defaults", "rw").
std::string option_words(std::string_view opt);

// ── what an entry is ───────────────────────────────────────────────────────
// The mounts the computer needs to start: /, /boot, /boot/efi, /efi, /home,
// /usr, /var, and swap. Whip won't remove these, and changing one takes a tick.
bool is_system_dir(std::string_view dir);
bool is_system(const FstabEntry& e);

struct Where {
    int           drive = -1;       // index into the drives given
    const Volume* vol = nullptr;    // the volume the spec names, when plugged in
};
// UUID= / LABEL= / PARTLABEL= / /dev/... / /dev/disk/by-uuid/... -> the volume
// (looking through LUKS / LVM children too). Not found -> {-1, nullptr}.
Where find_volume(std::string_view spec, const std::vector<Drive>& drives);
// Pseudo filesystems with no device: tmpfs, proc, sysfs, devpts, nfs (network).
bool no_device(const FstabEntry& e);

struct EntryWords {
    std::string              title;     // "Your Fedora system", "/mnt/data"
    std::string              what;      // "Btrfs, subvolume root, on APPLE SSD (nvme0n1p6)"
    std::string              status;    // "Mounted now" / "Plugged in, not mounted" / "Not plugged in"
    std::string              status_class;   // "ok" / "note" / "dim"
    std::vector<std::string> options;   // each option in words
    std::vector<std::string> warnings;
    bool                     system = false;
    bool                     locked = false;   // Whip can't change it (short line)
    std::string              why_locked;
};
// `mounted`: the mount points in use now (from /proc/self/mounts).
EntryWords describe(const FstabEntry& e, const std::vector<Drive>& drives,
                    const std::vector<std::string>& mounted);

// ── a new entry ────────────────────────────────────────────────────────────
// What goes in fstab for a filesystem: the mount type ("ntfs" -> "ntfs3",
// "crypto_LUKS" -> ""), "" when it can't be mounted from fstab by Whip.
std::string mount_type(std::string_view fstype);
// The entry Whip offers for a volume: UUID=, /mnt/<label>, the type, and
// options that can't hang start-up: nofail and a 10 s wait (plus uid / gid /
// umask for FAT, exFAT and NTFS, which have no owners of their own).
// `taken`: mount points already used, so /mnt/data becomes /mnt/data-2.
FstabEntry suggest_entry(const Volume& v, const Drive& d, unsigned uid, unsigned gid,
                         const std::vector<std::string>& taken);
// Why a volume can't be added ("" when it can): no UUID, no filesystem, swap,
// encrypted, Apple's, on the Mac's own drive.
std::string cannot_add(const Volume& v, const Drive& d);
// A safe folder name from a label: "My Stick!" -> "My-Stick".
std::string folder_name(std::string_view label);

struct Check {
    std::vector<std::string> errors;     // can't keep the entry like this
    std::vector<std::string> warnings;   // can, but say so
};
// Everything wrong with `e` as an entry among `others` (the draft's other
// entries). `was`: the entry before this edit (nullopt when it is new).
Check check_entry(const FstabEntry& e, const std::vector<FstabEntry>& others,
                  const std::optional<FstabEntry>& was, const std::vector<Drive>& drives);

// findmnt --verify --verbose output -> its problems in words ([E] and [W]
// lines, the two common ones translated). Empty when it found nothing.
std::vector<std::string> findmnt_words(std::string_view out);

// ── the draft: an undo store (model/Undo.hpp's contract) ────────────────────
class FstabDraft {
public:
    using Id = int;
    using Value = FstabEntry;

    std::optional<Value> get(const Id& id) const;
    void put(const Id& id, const std::optional<Value>& v);

    // Read the file afresh: the draft and the base both become it. Ids start over.
    void load(FstabFile f);
    // The file was read again (after Save, or Read again): the file becomes the
    // base. A line the draft already has keeps its id (the journal's steps
    // still name it); an edit, removal or addition not saved yet stays in the
    // draft, so a Save that failed half-way loses nothing.
    void reload(FstabFile f);

    const FstabFile& base() const { return m_file; }
    // The draft's entries in file order (ids alongside).
    std::vector<std::pair<Id, FstabEntry>> entries() const;
    std::vector<FstabEntry> others(Id except) const;
    Id   next_id() const { return m_next; }
    // A new entry goes after the last one.
    double end_order() const;
    // Entries in the base the draft no longer has (shown struck through).
    std::vector<std::pair<Id, FstabEntry>> removed() const;
    // The base entry with this id, if any (a "Changed" badge compares).
    std::optional<FstabEntry> base_entry(Id id) const;

    struct Change {
        enum class Kind { Remove, Update, Add } kind;
        std::optional<FstabEntry> before, after;
        std::string words() const;   // "Remove /mnt/old", "Change /home", "Add /mnt/data"
    };
    // Base -> draft as UDisks calls, in the order Save runs them: removes,
    // updates, adds. A draft entry with the same six fields is no change.
    std::vector<Change> changes() const;
    bool dirty() const { return !changes().empty(); }
    // The file as it will be once UDisks has made the changes (updates and
    // adds land at the end, as UDisks puts them).
    std::string preview() const;

    // The one-door gate (as model::Theme): writes outside the journal count.
    void set_door(std::function<bool()> open) { m_door = std::move(open); }
    int  stray_writes() const { return m_stray; }

private:
    FstabFile                  m_file;
    std::map<Id, FstabEntry>   m_now;
    std::map<Id, FstabEntry>   m_base;   // the file's entries, by id
    Id                         m_next = 1;
    std::function<bool()>      m_door;
    int                        m_stray = 0;
};

}  // namespace whip::model
