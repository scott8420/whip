#pragma once
// model/Smart.hpp -- a drive's health (SMART), in plain words. GTK-free.
//
// s006. Drives keep a record of their own wear and trouble: SATA drives as
// "SMART attributes", NVMe drives as one "health log". Whip reads it two ways:
//
//   * UDisks2 (no password): Drive.Ata properties, or NVMe.Controller
//     properties + SmartGetAttributes. The UI side reads the D-Bus values
//     and hands them to from_udisks_ata / from_udisks_nvme.
//   * smartctl (smartmontools, asks for the password through pkexec):
//     `smartctl -j -x /dev/X`, parsed by parse_smartctl_json. It knows more
//     drives (and more about each), so it is the "look harder" button.
//
// Both fill one SmartData; judge() turns it into a verdict -- Good / Keep an
// eye on it / Failing / Unknown -- with the reasons in plain words, and
// facts() lists the numbers worth knowing. Drives that keep no record
// (USB sticks, SD cards, virtual disks) and the Apple SSD on Asahi Linux
// (which answers only part of Linux's questions) are said plainly, not
// shown as errors.

#include "model/Drives.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace whip::model {

struct SmartData {
    std::string source;          // "UDisks2" / "smartctl"
    std::string kind;            // "nvme" / "ata" / "" (didn't say)
    bool        available = false;   // the drive answered with health data
    std::string why_none;        // when not: what the reader said

    std::optional<bool> passed;  // the drive's own overall verdict
    // NVMe critical warnings, by name: "spare", "temperature", "degraded",
    // "readonly", "volatile_mem", "pmr_readonly".
    std::vector<std::string> warnings;

    std::optional<std::uint64_t> power_on_hours;
    std::optional<double>        temp_c;
    std::optional<int>           percent_used;      // NVMe: share of rated life used (can pass 100)
    std::optional<int>           avail_spare;       // NVMe: spare blocks left, %
    std::optional<int>           spare_thresh;      // NVMe: the maker's warning line, %
    std::optional<std::uint64_t> bytes_read, bytes_written;
    std::optional<std::uint64_t> power_cycles, unsafe_shutdowns;
    std::optional<std::uint64_t> media_errors;      // NVMe: data it couldn't read back
    std::optional<std::uint64_t> error_log_entries;
    std::optional<std::int64_t>  bad_sectors;       // ATA: reallocated + pending
    std::optional<int>           attrs_failing;     // ATA: attributes past the maker's line now
    std::optional<int>           attrs_failed_past;
    std::string                  selftest;          // last self-test, in words ("" none)
};

// smartctl -j -a / -x output. A drive smartctl couldn't talk to gives
// available = false and its message in why_none.
SmartData parse_smartctl_json(std::string_view text);

// UDisks2's Drive.Ata properties (temperature in kelvin, as UDisks gives it).
SmartData from_udisks_ata(bool supported, bool enabled, bool failing, std::uint64_t power_on_seconds,
                          double temp_kelvin, int attrs_failing, int attrs_failed_past,
                          std::int64_t bad_sectors, std::string selftest_status, std::uint64_t updated);
// UDisks2's NVMe.Controller properties + SmartGetAttributes' dictionary
// (avail_spare, spare_thresh, percent_used, total_data_read/written in
// bytes, power_cycles, unsafe_shutdowns, media_errors, num_err_log_entries).
SmartData from_udisks_nvme(std::vector<std::string> critical_warnings, std::uint64_t power_on_hours,
                           unsigned temp_kelvin, const std::map<std::string, std::uint64_t>& attrs,
                           std::string selftest_status, std::uint64_t updated);

enum class SmartHealth { Good, Watch, Failing, Unknown };

struct SmartVerdict {
    SmartHealth              health = SmartHealth::Unknown;
    std::string              chip;      // "Good" / "Keep an eye on it" / "Failing" / "No health record"
    std::string              words;     // one paragraph
    std::vector<std::string> reasons;   // each problem, in a sentence
};

// `d`: the drive, for the words when there is no record (USB stick, Apple
// SSD, virtual disk). May be null.
SmartVerdict judge(const SmartData& s, const Drive* d);

// "Power-on time" -> "1 year 23 days (9,312 hours)", and so on: the facts
// worth showing, in order, skipping what the drive didn't say.
std::vector<std::pair<std::string, std::string>> smart_facts(const SmartData& s);

// Whether Linux can ask this drive for a record at all, before asking:
// "" yes, else why not ("USB sticks keep no health record", ...).
std::string smart_none_reason(const Drive& d);

// "9312" -> "1 year 23 days"; "47" -> "1 day 23 hours".
std::string hours_words(std::uint64_t hours);

// Which drives share one health record: an NVMe controller's namespaces
// (nvme0n1, nvme0n2... -> "nvme0"; on a Mac, n2 and n3 are Apple's firmware
// areas of the same SSD). Anything else: its path. The Health page shows
// one card per key.
std::string health_key(const Drive& d);

// The text for Copy report.
std::string smart_report(const Drive& d, const SmartData& s);

}  // namespace whip::model
