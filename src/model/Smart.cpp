#include "model/Smart.hpp"
#include "model/Help.hpp"

#include "json.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace whip::model {

using json = nlohmann::json;

namespace {

bool apple_ssd(const Drive& d) { return d.model.rfind("APPLE SSD", 0) == 0; }

std::string thousands(std::uint64_t v) {
    std::string s = std::to_string(v);
    for (int i = int(s.size()) - 3; i > 0; i -= 3) s.insert(std::size_t(i), ",");
    return s;
}

template <class T>
std::optional<T> num(const json& o, const char* key) {
    auto it = o.find(key);
    if (it == o.end() || !it->is_number()) return std::nullopt;
    return it->get<T>();
}

const char* kWarnNames[] = {"spare", "temperature", "degraded", "readonly", "volatile_mem", "pmr_readonly"};

std::string warning_words(const std::string& w) {
    if (w == "spare") return "It is running out of spare blocks, the reserve it swaps in for worn-out ones.";
    if (w == "temperature") return "It is too hot, or has been, past the maker's limit.";
    if (w == "degraded") return "It says its reliability is degraded: too many errors inside.";
    if (w == "readonly") return "It has switched itself to read-only to protect your data.";
    if (w == "volatile_mem") return "Its power-loss backup has failed.";
    if (w == "pmr_readonly") return "Part of its memory has become read-only.";
    return "It raised a warning (\"" + w + "\").";
}

}  // namespace

std::string hours_words(std::uint64_t h) {
    if (h < 48) return std::to_string(h) + (h == 1 ? " hour" : " hours");
    const std::uint64_t days = h / 24;
    if (days < 365) {
        const std::uint64_t rest = h % 24;
        return std::to_string(days) + " days" + (rest ? " " + std::to_string(rest) + (rest == 1 ? " hour" : " hours") : "");
    }
    const std::uint64_t years = days / 365, d = days % 365;
    return std::to_string(years) + (years == 1 ? " year" : " years") +
           (d ? " " + std::to_string(d) + (d == 1 ? " day" : " days") : "");
}

SmartData parse_smartctl_json(std::string_view text) {
    SmartData s;
    s.source = "smartctl";
    json j = json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        s.why_none = "smartctl's output wasn't readable.";
        return s;
    }
    std::string msg;
    if (auto sc = j.find("smartctl"); sc != j.end() && sc->is_object())
        if (auto m = sc->find("messages"); m != sc->end() && m->is_array())
            for (const auto& e : *m)
                if (e.contains("string") && e["string"].is_string()) {
                    if (!msg.empty()) msg += " ";
                    msg += e["string"].get<std::string>();
                }
    if (auto d = j.find("device"); d != j.end() && d->is_object()) {
        const std::string p = d->value("protocol", "");
        if (p == "NVMe") s.kind = "nvme";
        else if (p == "ATA") s.kind = "ata";
    }
    if (auto ss = j.find("smart_status"); ss != j.end() && ss->is_object() && ss->contains("passed") &&
                                          (*ss)["passed"].is_boolean()) {
        s.passed = (*ss)["passed"].get<bool>();
        s.available = true;
    }
    if (auto p = j.find("power_on_time"); p != j.end() && p->is_object()) s.power_on_hours = num<std::uint64_t>(*p, "hours");
    if (auto t = j.find("temperature"); t != j.end() && t->is_object())
        if (auto c = num<double>(*t, "current"); c && *c > 0) s.temp_c = *c;
    s.power_cycles = num<std::uint64_t>(j, "power_cycle_count");

    if (auto n = j.find("nvme_smart_health_information_log"); n != j.end() && n->is_object()) {
        s.available = true;
        s.kind = "nvme";
        if (auto cw = num<int>(*n, "critical_warning"))
            for (int b = 0; b < 6; ++b)
                if (*cw & (1 << b)) s.warnings.push_back(kWarnNames[b]);
        if (!s.temp_c) if (auto t = num<double>(*n, "temperature"); t && *t > 0) s.temp_c = *t;
        s.avail_spare = num<int>(*n, "available_spare");
        s.spare_thresh = num<int>(*n, "available_spare_threshold");
        s.percent_used = num<int>(*n, "percentage_used");
        if (auto r = num<std::uint64_t>(*n, "data_units_read")) s.bytes_read = *r * 512000ull;
        if (auto w = num<std::uint64_t>(*n, "data_units_written")) s.bytes_written = *w * 512000ull;
        if (auto c = num<std::uint64_t>(*n, "power_cycles")) s.power_cycles = c;
        if (!s.power_on_hours) s.power_on_hours = num<std::uint64_t>(*n, "power_on_hours");
        s.unsafe_shutdowns = num<std::uint64_t>(*n, "unsafe_shutdowns");
        s.media_errors = num<std::uint64_t>(*n, "media_errors");
        s.error_log_entries = num<std::uint64_t>(*n, "num_err_log_entries");
    }
    if (auto a = j.find("ata_smart_attributes"); a != j.end() && a->is_object() && a->contains("table") &&
                                                 (*a)["table"].is_array()) {
        s.available = true;
        s.kind = "ata";
        int now = 0, past = 0;
        std::optional<std::int64_t> realloc, pending, offline;
        for (const auto& at : (*a)["table"]) {
            const std::string wf = at.value("when_failed", "");
            if (wf == "now") ++now;
            else if (wf == "past") ++past;
            const int id = at.value("id", 0);
            std::optional<std::int64_t> raw;
            if (auto r = at.find("raw"); r != at.end() && r->is_object()) raw = num<std::int64_t>(*r, "value");
            if (id == 5) realloc = raw;
            else if (id == 197) pending = raw;
            else if (id == 198) offline = raw;
        }
        // Moved aside (5) plus waiting to be (197; 198 usually repeats it).
        if (realloc || pending || offline)
            s.bad_sectors = realloc.value_or(0) + std::max(pending.value_or(0), offline.value_or(0));
        s.attrs_failing = now;
        s.attrs_failed_past = past;
    }
    // The last self-test.
    if (auto t = j.find("ata_smart_self_test_log"); t != j.end() && t->is_object()) {
        if (auto st = t->find("standard"); st != t->end() && st->contains("table") && (*st)["table"].is_array() &&
                                           !(*st)["table"].empty()) {
            const auto& e = (*st)["table"][0];
            if (e.contains("status") && e["status"].is_object())
                s.selftest = e["status"].value("string", "");
        }
    } else if (auto t2 = j.find("nvme_self_test_log"); t2 != j.end() && t2->is_object()) {
        if (auto tab = t2->find("table"); tab != t2->end() && tab->is_array() && !tab->empty()) {
            const auto& e = (*tab)[0];
            if (e.contains("self_test_result") && e["self_test_result"].is_object())
                s.selftest = e["self_test_result"].value("string", "");
        }
    }
    if (!s.available)
        s.why_none = msg.empty() ? "smartctl got no health record from this drive." : msg;
    return s;
}

SmartData from_udisks_ata(bool supported, bool enabled, bool failing, std::uint64_t power_on_seconds,
                          double temp_kelvin, int attrs_failing, int attrs_failed_past, std::int64_t bad_sectors,
                          std::string selftest_status, std::uint64_t updated) {
    SmartData s;
    s.source = "UDisks2";
    s.kind = "ata";
    if (!supported) { s.why_none = "The drive says it has no SMART."; return s; }
    if (!enabled) { s.why_none = "SMART is switched off in the drive."; return s; }
    if (updated == 0) { s.why_none = "UDisks2 hasn't read the drive's record yet."; return s; }
    s.available = true;
    s.passed = !failing;
    if (power_on_seconds) s.power_on_hours = power_on_seconds / 3600;
    if (temp_kelvin > 0) s.temp_c = temp_kelvin - 273.15;
    if (attrs_failing >= 0) s.attrs_failing = attrs_failing;
    if (attrs_failed_past >= 0) s.attrs_failed_past = attrs_failed_past;
    if (bad_sectors >= 0) s.bad_sectors = bad_sectors;
    if (selftest_status == "success") s.selftest = "Completed without error";
    else if (selftest_status == "inprogress") s.selftest = "Running now";
    else if (!selftest_status.empty() && selftest_status != "unknown") s.selftest = "Ended: " + selftest_status;
    return s;
}

SmartData from_udisks_nvme(std::vector<std::string> critical_warnings, std::uint64_t power_on_hours,
                           unsigned temp_kelvin, const std::map<std::string, std::uint64_t>& a,
                           std::string selftest_status, std::uint64_t updated) {
    SmartData s;
    s.source = "UDisks2";
    s.kind = "nvme";
    if (updated == 0 && a.empty()) { s.why_none = "UDisks2 couldn't read the drive's health log."; return s; }
    s.available = true;
    s.warnings = std::move(critical_warnings);
    s.passed = s.warnings.empty();
    if (power_on_hours) s.power_on_hours = power_on_hours;
    if (temp_kelvin > 0) s.temp_c = double(temp_kelvin) - 273.15;
    auto get = [&](const char* k) -> std::optional<std::uint64_t> {
        auto it = a.find(k);
        return it == a.end() ? std::nullopt : std::optional<std::uint64_t>(it->second);
    };
    if (auto v = get("avail_spare")) s.avail_spare = int(*v);
    if (auto v = get("spare_thresh")) s.spare_thresh = int(*v);
    if (auto v = get("percent_used")) s.percent_used = int(*v);
    s.bytes_read = get("total_data_read");
    s.bytes_written = get("total_data_written");
    s.power_cycles = get("power_cycles");
    s.unsafe_shutdowns = get("unsafe_shutdowns");
    s.media_errors = get("media_errors");
    s.error_log_entries = get("num_err_log_entries");
    if (selftest_status == "success") s.selftest = "Completed without error";
    else if (selftest_status == "inprogress") s.selftest = "Running now";
    else if (!selftest_status.empty() && selftest_status != "unknown") s.selftest = "Ended: " + selftest_status;
    return s;
}

std::string health_key(const Drive& d) {
    const std::string& n = d.dev.name;
    if (n.rfind("nvme", 0) == 0) {
        const auto at = n.find('n', 4);
        if (at != std::string::npos && at > 4) return n.substr(0, at);
    }
    return d.dev.path;
}

std::string smart_none_reason(const Drive& d) {
    if (d.dev.type == "rom") return "Optical drives keep no health record.";
    if (d.dev.type == "loop") return "A loop device is a file posing as a drive: no health record.";
    if (d.dev.name.rfind("zram", 0) == 0) return "zram is compressed memory, not a drive.";
    if (d.tran == "virtio" || d.dev.name.rfind("vd", 0) == 0)
        return "A virtual disk (this is a virtual machine): the real drive is on the host.";
    if (d.dev.name.rfind("mmcblk", 0) == 0)
        return "SD and eMMC cards keep no health record Linux can read.";
    return {};
}

SmartVerdict judge(const SmartData& s, const Drive* d) {
    SmartVerdict v;
    if (!s.available) {
        v.health = SmartHealth::Unknown;
        v.chip = "No health record";
        if (d && apple_ssd(*d))
            v.words = "This is the Mac's own Apple SSD. Apple's storage controller isn't a standard NVMe "
                      "drive, and on Asahi Linux it may answer only part of the health questions Linux asks, "
                      "or none. A missing record here says nothing bad about the drive. macOS can show "
                      "more: System Information -> NVMExpress has its \"S.M.A.R.T. status\", and smartctl "
                      "(Homebrew smartmontools) its wear.";
        else if (d && !smart_none_reason(*d).empty())
            v.words = smart_none_reason(*d);
        else if (d && (d->tran == "usb" || d->removable))
            v.words = "USB sticks and memory cards keep no health record, and many USB cases for SSDs "
                      "and hard disks don't pass it through. Read with smartctl tries harder (it knows many "
                      "USB cases). For a stick, the honest test is writing to all of it and reading it back.";
        else
            v.words = "This drive didn't give Linux a health record" +
                      (s.why_none.empty() ? std::string(".") : " (" + s.why_none + ").") +
                      " Read with smartctl asks harder.";
        return v;
    }

    bool failing = false, watch = false;
    auto bad = [&](std::string r) { v.reasons.push_back(std::move(r)); failing = true; };
    auto eye = [&](std::string r) { v.reasons.push_back(std::move(r)); watch = true; };

    if (s.passed && !*s.passed && s.warnings.empty())
        bad("The drive itself says it is failing (its SMART overall check failed).");
    for (const auto& w : s.warnings) {
        if (w == "temperature") eye(warning_words(w));
        else bad(warning_words(w));
    }
    if (s.attrs_failing && *s.attrs_failing > 0)
        bad(std::to_string(*s.attrs_failing) + (*s.attrs_failing == 1 ? " health value is" : " health values are") +
            " past the maker's failure line right now.");
    if (s.bad_sectors && *s.bad_sectors > 0) {
        const std::string n = thousands(std::uint64_t(*s.bad_sectors));
        if (*s.bad_sectors >= 100)
            bad(n + " bad sectors: the surface is wearing out. Copy off what matters.");
        else
            eye(n + (*s.bad_sectors == 1 ? " bad sector" : " bad sectors") +
                " (moved aside or waiting to be). A few can stay that way for years; a growing number is a "
                "warning. Check again in a while.");
    }
    if (s.attrs_failed_past && *s.attrs_failed_past > 0)
        eye(std::to_string(*s.attrs_failed_past) + (*s.attrs_failed_past == 1 ? " health value was" : " health values were") +
            " past the maker's line in the past, though not now.");
    if (s.percent_used) {
        if (*s.percent_used >= 100)
            eye("It has used " + std::to_string(*s.percent_used) + "% of the writing its maker rated it for. "
                "Many go well past 100%, but it is past its warranty's promise.");
        else if (*s.percent_used >= 80)
            eye("It has used " + std::to_string(*s.percent_used) + "% of the writing its maker rated it for.");
    }
    if (s.avail_spare && s.spare_thresh && *s.avail_spare > *s.spare_thresh && *s.avail_spare <= *s.spare_thresh + 10 &&
        std::find(s.warnings.begin(), s.warnings.end(), "spare") == s.warnings.end())
        eye("Its spare blocks are down to " + std::to_string(*s.avail_spare) + "%, near the maker's warning line of " +
            std::to_string(*s.spare_thresh) + "%.");
    if (s.media_errors && *s.media_errors > 0)
        eye(thousands(*s.media_errors) + (*s.media_errors == 1 ? " time" : " times") +
            " it couldn't read data back. Keep a backup and watch whether this number grows.");
    if (s.temp_c && *s.temp_c >= 70 &&
        std::find(s.warnings.begin(), s.warnings.end(), "temperature") == s.warnings.end())
        eye("It is hot: " + std::to_string(int(std::lround(*s.temp_c))) + " °C.");
    if (!s.selftest.empty() && s.selftest.find("without error") == std::string::npos &&
        s.selftest.find("Running") == std::string::npos && s.selftest.find("progress") == std::string::npos &&
        s.selftest.find("Aborted") == std::string::npos && s.selftest.find("aborted") == std::string::npos &&
        s.selftest.find("Interrupted") == std::string::npos)
        eye("Its last self-test didn't pass: " + s.selftest + ".");

    if (failing) {
        v.health = SmartHealth::Failing;
        v.chip = "Failing";
        v.words = "This drive reports trouble. Copy anything you care about off it now, and don't trust "
                  "it with new data.";
    } else if (watch) {
        v.health = SmartHealth::Watch;
        v.chip = "Keep an eye on it";
        v.words = "Working, but with signs worth watching. Make sure it is backed up.";
    } else {
        v.health = SmartHealth::Good;
        v.chip = "Good";
        v.words = "The drive reports no problems.";
        if (s.percent_used)
            v.words += " It has used " + std::to_string(*s.percent_used) + "% of its rated life.";
    }
    if (d && apple_ssd(*d))
        v.words += " (Apple's controller may leave some of these questions unanswered; a missing number "
                   "is Apple's choice, not a fault.)";
    return v;
}

std::vector<std::pair<std::string, std::string>> smart_facts(const SmartData& s) {
    std::vector<std::pair<std::string, std::string>> f;
    if (!s.available) return f;
    if (s.power_on_hours)
        f.push_back({"Switched on for", hours_words(*s.power_on_hours) + " (" + thousands(*s.power_on_hours) + " hours)"});
    if (s.percent_used) f.push_back({"Life used", std::to_string(*s.percent_used) + "% of its rated writing"});
    if (s.avail_spare)
        f.push_back({"Spare blocks", std::to_string(*s.avail_spare) + "% left" +
                                         (s.spare_thresh ? " (warns below " + std::to_string(*s.spare_thresh) + "%)" : "")});
    if (s.bytes_written) f.push_back({"Written", human_size(*s.bytes_written) + " in its life"});
    if (s.bytes_read) f.push_back({"Read", human_size(*s.bytes_read) + " in its life"});
    if (s.temp_c) f.push_back({"Temperature", std::to_string(int(std::lround(*s.temp_c))) + " °C"});
    if (s.bad_sectors) f.push_back({"Bad sectors", thousands(std::uint64_t(std::max<std::int64_t>(0, *s.bad_sectors)))});
    if (s.media_errors) f.push_back({"Read errors", thousands(*s.media_errors)});
    if (s.power_cycles) f.push_back({"Times started", thousands(*s.power_cycles)});
    if (s.unsafe_shutdowns)
        f.push_back({"Power lost", thousands(*s.unsafe_shutdowns) + " times without a clean stop (usually harmless)"});
    if (!s.selftest.empty()) f.push_back({"Last self-test", s.selftest});
    f.push_back({"Read by", s.source});
    return f;
}

std::string smart_report(const Drive& d, const SmartData& s) {
    const auto v = judge(s, &d);
    std::string r = drive_title(d) + " (" + d.dev.path + ", " + human_size(d.dev.size) + ")\n";
    if (!d.serial.empty()) r += "  Serial: " + d.serial + "\n";
    r += "  Health: " + v.chip + ". " + v.words + "\n";
    for (const auto& reason : v.reasons) r += "  - " + reason + "\n";
    for (const auto& [k, val] : smart_facts(s)) r += "  " + k + ": " + val + "\n";
    if (!s.available && !s.why_none.empty()) r += "  (" + s.source + ": " + s.why_none + ")\n";
    return r;
}

}  // namespace whip::model
