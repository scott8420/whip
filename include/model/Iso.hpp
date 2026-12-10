#pragma once
// model/Iso.hpp -- writing a bootable USB stick from an ISO, as data. GTK-free.
//
// Scott (s005): "the iso writer ... we can just get a fedora for x86_64".
// The steps a careful person takes by hand, in order:
//
//   1. Know what the ISO is: its volume name ("Fedora-WS-Live-41-1-4"), its
//      size, and whether it is a HYBRID image -- an ISO that also carries an
//      MBR / GPT so that, copied byte for byte to a stick, the stick boots.
//      Linux ISOs are; Windows ISOs aren't (they need a different tool).
//   2. Check it is the file its makers published: SHA-256 against their
//      CHECKSUM file (Fedora: "SHA256 (name.iso) = hex", inside a PGP
//      signature) or a sum pasted from the download page.
//   3. Copy it to the WHOLE stick (not a partition), byte for byte.
//   4. Read it back and compare, so a fake-capacity or failing stick is
//      caught now, not at boot time.
//
// The hashing and the reading are here (headless, tested); opening the
// device is UDisks2's job (polkit) and the copying loop is the UI side's
// worker thread (IsoPage).

#include "model/Drives.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace whip::model {

// ── SHA-256 (FIPS 180-4), streaming ────────────────────────────────────────
class Sha256 {
public:
    Sha256();
    void update(const void* data, std::size_t n);
    std::array<std::uint8_t, 32> finish();          // the object is spent after
    static std::string hex(const std::array<std::uint8_t, 32>& d);

private:
    void block(const std::uint8_t* p);
    std::uint32_t m_h[8];
    std::uint8_t  m_buf[64];
    std::size_t   m_len = 0;      // bytes in m_buf
    std::uint64_t m_total = 0;    // bytes seen
};

// ── checksum files and pasted sums ─────────────────────────────────────────
struct SumEntry {
    std::string algo;   // "SHA256" (upper case), "" when the line didn't say
    std::string name;   // the file the sum is for
    std::string hex;    // lower case
};
// Every sum in a CHECKSUM / SHA256SUMS file: BSD style ("SHA256 (f) = hex",
// Fedora's) and GNU style ("hex  f" / "hex *f"). PGP armour and comments are
// skipped. Only 64-hex-digit (SHA-256) sums are kept.
std::vector<SumEntry> parse_checksums(std::string_view text);
// The SHA-256 for `iso_name` (a file name, no folder), or "".
std::string find_sum(const std::vector<SumEntry>& sums, std::string_view iso_name);
// Is this file (next to the ISO) one that may hold its sum? Fedora's
// "Fedora-Workstation-41-1.4-x86_64-CHECKSUM", "SHA256SUMS", "x.iso.sha256",
// "sha256sum.txt".
bool is_checksum_name(std::string_view file_name);
// The sum for `iso_name` in such a file's text: a listed sum, or the file's
// only content when it is one bare sum (some sites publish "x.iso.sha256"
// holding just the hex). "" when none.
std::string sum_from_text(std::string_view text, std::string_view iso_name);
// A pasted sum, cleaned: spaces and a leading "sha256:" dropped, lower case.
// "" unless it is 64 hex digits.
std::string clean_sum(std::string_view pasted);

// ── what the ISO is ────────────────────────────────────────────────────────
struct IsoInfo {
    std::uint64_t size = 0;
    bool          iso9660 = false;    // "CD001" at sector 16
    std::string   volume;             // the ISO 9660 volume id, trimmed
    bool          hybrid = false;     // an MBR boot signature at byte 510
    bool          gpt = false;        // "EFI PART" at byte 512
};
// From the first 34 KiB of the file (at least 32768 + 2048 bytes for the
// volume descriptor) and its size.
IsoInfo read_iso_header(std::string_view head, std::uint64_t size);
// Plain words about it: "Fedora-WS-Live-41-1-4, 2.3 GB, boots from USB (BIOS
// and UEFI)" / a warning when it isn't hybrid.
std::string iso_words(const IsoInfo& i);
// Why this ISO can't go on this drive, or "": the drive must be one Whip
// may change (refuse()) and big enough.
std::string iso_refuse(const Drive& d, const IsoInfo& i, bool allow_loop = false);

// Bytes per second -> "34 MB/s"; seconds -> "2 min 10 s".
std::string rate_words(double bytes_per_s);
std::string eta_words(double seconds);

// Where to get one: the official download pages Whip lists.
struct IsoSource { std::string name, what, url; };
const std::vector<IsoSource>& iso_sources();

}  // namespace whip::model
