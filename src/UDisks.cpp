#include "UDisks.hpp"
#include "Log.hpp"

#include <giomm/unixfdlist.h>
#include <glibmm/variant.h>

#include <fcntl.h>

#include <map>

namespace whip {

namespace {

constexpr const char* kName = "org.freedesktop.UDisks2";
constexpr int kLongTimeout = 30 * 60 * 1000;   // a slow stick and mkfs.ntfs: be patient

using VMap = std::map<Glib::ustring, Glib::VariantBase>;

Glib::VariantBase s(const std::string& v) { return Glib::Variant<Glib::ustring>::create(v); }
Glib::VariantBase t(std::uint64_t v)      { return Glib::Variant<guint64>::create(v); }
Glib::VariantBase b(bool v)               { return Glib::Variant<bool>::create(v); }
Glib::VariantBase m(const VMap& v)        { return Glib::Variant<VMap>::create(v); }

// An fstab configuration item: ('fstab', {fsname, dir, type, opts: ay;
// freq, passno: i}). Strings go UNESCAPED; UDisks escapes them in the file.
Glib::VariantBase fstab_item(const model::FstabEntry& e) {
    auto ay = [](const std::string& v) -> Glib::VariantBase { return Glib::Variant<std::string>::create(v); };
    VMap d{{"fsname", ay(e.spec)}, {"dir", ay(e.dir)}, {"type", ay(e.type)}, {"opts", ay(e.opts)},
           {"freq", Glib::Variant<gint32>::create(e.freq)}, {"passno", Glib::Variant<gint32>::create(e.passno)}};
    return Glib::VariantContainerBase::create_tuple({Glib::Variant<Glib::ustring>::create("fstab"),
                                                     Glib::Variant<VMap>::create(d)});
}

Glib::VariantContainerBase tuple(const std::vector<Glib::VariantBase>& v) {
    return Glib::VariantContainerBase::create_tuple(v);
}

// UDisks' errors read "GDBus.Error:org.freedesktop.UDisks2.Error.Failed: Error
// creating ...": keep the human half.
std::string human(const Glib::Error& e) {
    std::string w = e.what();
    if (auto at = w.find(": "); w.rfind("GDBus.Error:", 0) == 0 && at != std::string::npos)
        w = w.substr(at + 2);
    return w;
}

}  // namespace

UDisks::~UDisks() {
    if (m_bus)
        for (guint id : m_subs) m_bus->signal_unsubscribe(id);
}

UDisks::UDisks() {
    try {
        m_bus = Gio::DBus::Connection::get_sync(Gio::DBus::BusType::SYSTEM);
    } catch (const Glib::Error& e) {
        m_error = "No system bus: " + std::string(e.what());
        if (auto lg = log::get(log::Area::Io)) lg->error("{}", m_error);
    }
}

bool UDisks::watch(std::function<void()> changed) {
    if (!m_bus) return false;
    auto slot = [changed](const Glib::RefPtr<Gio::DBus::Connection>&, const Glib::ustring&,
                          const Glib::ustring& path, const Glib::ustring&, const Glib::ustring& member,
                          const Glib::VariantContainerBase&) {
        if (auto lg = log::get(log::Area::Io)) lg->debug("udisks signal: {} {}", member.raw(), path.raw());
        changed();
    };
    for (const char* member : {"InterfacesAdded", "InterfacesRemoved"})
        m_subs.push_back(m_bus->signal_subscribe(slot, kName, "org.freedesktop.DBus.ObjectManager",
                                                 member, "/org/freedesktop/UDisks2"));
    m_subs.push_back(m_bus->signal_subscribe(slot, kName, "org.freedesktop.DBus.Properties",
                                             "PropertiesChanged"));
    if (auto lg = log::get(log::Area::Io)) lg->info("watching UDisks2 for drives coming and going");
    return true;
}

void UDisks::can_format(const std::string& type, CanFormatDone done) {
    if (!m_bus) { done(false, ""); return; }
    m_bus->call("/org/freedesktop/UDisks2/Manager", "org.freedesktop.UDisks2.Manager", "CanFormat",
                tuple({s(type)}),
                [this, type, done](Glib::RefPtr<Gio::AsyncResult>& r) {
                    try {
                        auto reply = m_bus->call_finish(r);
                        Glib::VariantContainerBase inner;
                        reply.get_child(inner, 0);   // (bs)
                        Glib::Variant<bool> ok;
                        Glib::Variant<Glib::ustring> bin;
                        inner.get_child(ok, 0);
                        inner.get_child(bin, 1);
                        done(ok.get(), bin.get());
                    } catch (const Glib::Error& e) {
                        if (auto lg = log::get(log::Area::Io)) lg->warn("CanFormat {}: {}", type, e.what());
                        done(false, "");
                    }
                },
                kName, 10000);
}

void UDisks::mount(const std::string& block, MountDone done) {
    if (!m_bus) { done(m_error.empty() ? "UDisks2 is not reachable." : m_error, ""); return; }
    if (auto lg = log::get(log::Area::Io)) lg->info("udisks: Filesystem.Mount on {}", block);
    m_bus->call(model::udisks_block_path(block), "org.freedesktop.UDisks2.Filesystem", "Mount",
                tuple({m(VMap{})}),
                [this, block, done](Glib::RefPtr<Gio::AsyncResult>& r) {
                    try {
                        auto reply = m_bus->call_finish(r);
                        Glib::Variant<Glib::ustring> where;
                        reply.get_child(where, 0);
                        if (auto lg = log::get(log::Area::Io)) lg->info("mounted {} at {}", block, where.get().raw());
                        done("", where.get());
                    } catch (const Glib::Error& e) {
                        if (auto lg = log::get(log::Area::Io)) lg->error("udisks: Mount {} failed: {}", block, e.what());
                        done(human(e), "");
                    }
                },
                kName, kLongTimeout, Gio::DBus::CallFlags::ALLOW_INTERACTIVE_AUTHORIZATION);
}

void UDisks::unmount(const std::string& block, bool force, JobDone done) {
    if (!m_bus) { done(m_error.empty() ? "UDisks2 is not reachable." : m_error, 0); return; }
    auto calls = std::make_shared<std::vector<Call>>();
    VMap opts;
    if (force) opts["force"] = b(true);
    calls->push_back({model::udisks_block_path(block), "org.freedesktop.UDisks2.Filesystem", "Unmount",
                      tuple({m(opts)})});
    if (auto lg = log::get(log::Area::Io)) lg->info("unmount {}{}", block, force ? " (force)" : "");
    run(calls, 0, [](int) {}, std::move(done));
}

void UDisks::delete_partition(const std::string& block, const std::vector<std::string>& mounted, JobDone done) {
    if (!m_bus) { done(m_error.empty() ? "UDisks2 is not reachable." : m_error, 0); return; }
    auto calls = std::make_shared<std::vector<Call>>();
    for (const auto& b : mounted)
        calls->push_back({model::udisks_block_path(b), "org.freedesktop.UDisks2.Filesystem", "Unmount",
                          tuple({m(VMap{})})});
    calls->push_back({model::udisks_block_path(block), "org.freedesktop.UDisks2.Partition", "Delete",
                      tuple({m(VMap{{"tear-down", b(true)}})})});
    if (auto lg = log::get(log::Area::Io)) lg->info("delete partition {} ({} call(s))", block, calls->size());
    run(calls, 0, [](int) {}, std::move(done));
}

void UDisks::create_partition(const std::string& drive_block, const std::string& table,
                              const model::PlannedPart& pp, JobDone done) {
    if (!m_bus) { done(m_error.empty() ? "UDisks2 is not reachable." : m_error, 0); return; }
    const model::FormatChoice* c = model::find_choice(pp.fs);
    if (!c) { done("Unknown format \"" + pp.fs + "\".", 0); return; }
    const bool gpt = table == "gpt";
    VMap fopts{{"label", s(pp.label)}};
    if (c->mbr_type == "0x83") fopts["take-ownership"] = b(true);
    VMap popts;
    if (!gpt) popts["partition-type"] = s("primary");
    auto calls = std::make_shared<std::vector<Call>>();
    calls->push_back({model::udisks_block_path(drive_block), "org.freedesktop.UDisks2.PartitionTable",
                      "CreatePartitionAndFormat",
                      tuple({t(pp.offset), t(pp.rest ? 0 : pp.size), s(gpt ? model::gpt_type(*c) : c->mbr_type),
                             s(gpt ? pp.label : ""), m(popts), s(c->id), m(fopts)})});
    if (auto lg = log::get(log::Area::Io))
        lg->info("new partition on {}: {} at {} ({} bytes{})", drive_block, c->id, pp.offset, pp.size,
                 pp.rest ? ", the rest" : "");
    run(calls, 0, [](int) {}, std::move(done));
}

void UDisks::format_drive(const model::Drive& d, const model::FormatPlan& plan,
                          StepBegun begun, JobDone done, bool force) {
    if (!m_bus) { done(m_error.empty() ? "UDisks2 is not reachable." : m_error, 0); return; }
    if (plan.parts.empty()) { done("Nothing to make.", 0); return; }
    for (const auto& pp : plan.parts)
        if (!model::find_choice(pp.fs)) { done("Unknown format \"" + pp.fs + "\".", 0); return; }

    auto calls = std::make_shared<std::vector<Call>>();
    // 1. Unmount what is mounted, deepest first (model::mounted_volumes).
    for (const auto& dev : model::mounted_volumes(d)) {
        const std::string name = dev.substr(dev.rfind('/') + 1);
        VMap uo;
        if (force) uo["force"] = b(true);
        calls->push_back({model::udisks_block_path(name), "org.freedesktop.UDisks2.Filesystem",
                          "Unmount", tuple({m(uo)})});
    }
    // 2. A new table (MBR "dos" or "gpt"). tear-down: lock LUKS / deactivate LVM on the way.
    const std::string drive = model::udisks_block_path(plan.drive_name);
    calls->push_back({drive, "org.freedesktop.UDisks2.Block", "Format",
                      tuple({s(plan.table), m(VMap{{"tear-down", b(true)}})})});
    // 3. Each partition at its offset, formatted. size 0 = as big as fits
    //    (the last row, "the rest"). Linux formats are handed to the user
    //    (take-ownership) so a stick is writable without sudo. On GPT the
    //    partition's own name is the label too.
    for (const auto& pp : plan.parts) {
        const model::FormatChoice* c = model::find_choice(pp.fs);
        VMap fopts{{"label", s(pp.label)}};
        if (c->mbr_type == "0x83") fopts["take-ownership"] = b(true);
        const bool gpt = plan.table == "gpt";
        VMap popts;
        if (!gpt) popts["partition-type"] = s("primary");
        calls->push_back({drive, "org.freedesktop.UDisks2.PartitionTable", "CreatePartitionAndFormat",
                          tuple({t(pp.offset), t(pp.rest ? 0 : pp.size),
                                 s(gpt ? model::gpt_type(*c) : c->mbr_type), s(gpt ? pp.label : ""),
                                 m(popts), s(c->id), m(fopts)})});
    }

    if (auto lg = log::get(log::Area::Io))
        lg->info("format {}: {} {} partition(s) on {} ({} call(s))", plan.drive_path, d.model,
                 plan.parts.size(), plan.table, calls->size());
    run(calls, 0, std::move(begun), std::move(done));
}

void UDisks::open_for_write(const std::string& drive_block, const std::vector<std::string>& mounted,
                            OpenDone done) {
    if (!m_bus) { done(m_error.empty() ? "UDisks2 is not reachable." : m_error, -1); return; }
    auto calls = std::make_shared<std::vector<Call>>();
    for (const auto& b : mounted)
        calls->push_back({model::udisks_block_path(b), "org.freedesktop.UDisks2.Filesystem", "Unmount",
                          tuple({m(VMap{})})});
    if (auto lg = log::get(log::Area::Io)) lg->info("open {} for writing ({} unmount(s) first)", drive_block, mounted.size());
    run(calls, 0, [](int) {}, [this, drive_block, done](std::string err, int) {
        if (!err.empty()) { done("Couldn't unmount it first: " + err, -1); return; }
        open_fd(drive_block, "OpenForRestore", tuple({m(VMap{})}), done);
    });
}

void UDisks::open_for_read(const std::string& drive_block, OpenDone done) {
    if (!m_bus) { done(m_error.empty() ? "UDisks2 is not reachable." : m_error, -1); return; }
    open_fd(drive_block, "OpenDevice",
            tuple({s("r"), m(VMap{{"flags", Glib::Variant<gint32>::create(O_DIRECT)}})}),
            [this, drive_block, done](std::string err, int fd) {
                if (err.empty()) { done("", fd); return; }
                if (auto lg = log::get(log::Area::Io)) lg->warn("OpenDevice(r, O_DIRECT) refused ({}), using OpenForBackup", err);
                open_fd(drive_block, "OpenForBackup", tuple({m(VMap{})}), done);
            });
}

void UDisks::open_fd(const std::string& block, const std::string& method,
                     Glib::VariantContainerBase args, OpenDone done) {
    if (auto lg = log::get(log::Area::Io)) lg->info("udisks: Block.{} on {}", method, block);
    m_bus->call(model::udisks_block_path(block), "org.freedesktop.UDisks2.Block", method, args,
                [this, block, method, done](Glib::RefPtr<Gio::AsyncResult>& r) {
                    try {
                        Glib::RefPtr<Gio::UnixFDList> fds;
                        auto reply = m_bus->call_finish(r, fds);
                        Glib::VariantBase hv;         // (h): an index into the fd list
                        reply.get_child(hv, 0);
                        const gint32 h = g_variant_is_of_type(hv.gobj(), G_VARIANT_TYPE_HANDLE)
                                             ? g_variant_get_handle(hv.gobj()) : -1;
                        if (!fds || h < 0 || h >= fds->get_length()) {
                            done("UDisks2 answered without a file to write to.", -1);
                            return;
                        }
                        const int fd = fds->get(h);   // a dup: ours to close
                        if (auto lg = log::get(log::Area::Io)) lg->info("udisks: {} {} -> fd {}", method, block, fd);
                        done("", fd);
                    } catch (const Glib::Error& e) {
                        if (auto lg = log::get(log::Area::Io)) lg->error("udisks: {} {} failed: {}", method, block, e.what());
                        done(human(e), -1);
                    }
                },
                Glib::RefPtr<Gio::UnixFDList>{}, kName, kLongTimeout,
                Gio::DBus::CallFlags::ALLOW_INTERACTIVE_AUTHORIZATION);
}

namespace {

using Props = std::map<Glib::ustring, Glib::VariantBase>;

// Any whole number UDisks2 sends (y q u t n i x, b as 0/1) as 64 bits.
std::optional<std::int64_t> whole(const Glib::VariantBase& v) {
    if (!v.gobj()) return std::nullopt;
    GVariant* g = const_cast<GVariant*>(v.gobj());
    switch (g_variant_classify(g)) {
        case G_VARIANT_CLASS_BYTE:    return g_variant_get_byte(g);
        case G_VARIANT_CLASS_UINT16:  return g_variant_get_uint16(g);
        case G_VARIANT_CLASS_INT16:   return g_variant_get_int16(g);
        case G_VARIANT_CLASS_UINT32:  return g_variant_get_uint32(g);
        case G_VARIANT_CLASS_INT32:   return g_variant_get_int32(g);
        case G_VARIANT_CLASS_UINT64:  return std::int64_t(g_variant_get_uint64(g));
        case G_VARIANT_CLASS_INT64:   return g_variant_get_int64(g);
        case G_VARIANT_CLASS_BOOLEAN: return g_variant_get_boolean(g) ? 1 : 0;
        default:                      return std::nullopt;
    }
}
double real(const Props& p, const char* k) {
    auto it = p.find(k);
    if (it == p.end() || !it->second.gobj()) return 0;
    GVariant* g = const_cast<GVariant*>(it->second.gobj());
    if (g_variant_is_of_type(g, G_VARIANT_TYPE_DOUBLE)) return g_variant_get_double(g);
    return double(whole(it->second).value_or(0));
}
std::int64_t intp(const Props& p, const char* k, std::int64_t dflt = 0) {
    auto it = p.find(k);
    return it == p.end() ? dflt : whole(it->second).value_or(dflt);
}
std::string strp(const Props& p, const char* k) {
    auto it = p.find(k);
    if (it == p.end() || !it->second.gobj()) return {};
    GVariant* g = const_cast<GVariant*>(it->second.gobj());
    return g_variant_is_of_type(g, G_VARIANT_TYPE_STRING) ? g_variant_get_string(g, nullptr) : std::string{};
}
std::vector<std::string> strv(const Props& p, const char* k) {
    std::vector<std::string> out;
    auto it = p.find(k);
    if (it == p.end() || !it->second.gobj()) return out;
    GVariant* g = const_cast<GVariant*>(it->second.gobj());
    if (!g_variant_is_of_type(g, G_VARIANT_TYPE_STRING_ARRAY)) return out;
    gsize n = 0;
    const gchar** a = g_variant_get_strv(g, &n);
    for (gsize i = 0; i < n; ++i) out.emplace_back(a[i]);
    g_free(a);
    return out;
}
Props props_of(const Glib::VariantContainerBase& reply) {
    Glib::Variant<Props> m;
    reply.get_child(m, 0);
    return m.get();
}

}  // namespace

void UDisks::read_health(const std::string& block, HealthDone done) {
    model::SmartData none;
    none.source = "UDisks2";
    if (!m_bus) { none.why_none = m_error.empty() ? "UDisks2 is not reachable." : m_error; done(none); return; }
    m_bus->call(model::udisks_block_path(block), "org.freedesktop.DBus.Properties", "Get",
                tuple({s("org.freedesktop.UDisks2.Block"), s("Drive")}),
                [this, block, done, none](Glib::RefPtr<Gio::AsyncResult>& r) mutable {
                    std::string drive;
                    try {
                        auto reply = m_bus->call_finish(r);
                        Glib::VariantBase boxed;
                        reply.get_child(boxed, 0);   // v
                        GVariant* inner = g_variant_get_variant(const_cast<GVariant*>(boxed.gobj()));
                        if (inner && g_variant_is_of_type(inner, G_VARIANT_TYPE_OBJECT_PATH))
                            drive = g_variant_get_string(inner, nullptr);
                        if (inner) g_variant_unref(inner);
                    } catch (const Glib::Error& e) {
                        none.why_none = human(e);
                        done(none);
                        return;
                    }
                    if (drive.empty() || drive == "/") {
                        none.why_none = "UDisks2 knows no drive behind " + block + ".";
                        done(none);
                        return;
                    }
                    health_from_drive(drive, done);
                },
                kName, 10000);
}

void UDisks::health_from_drive(const std::string& drive, HealthDone done) {
    // ATA first; a drive that isn't ATA answers "no such interface".
    m_bus->call(drive, "org.freedesktop.DBus.Properties", "GetAll", tuple({s("org.freedesktop.UDisks2.Drive.Ata")}),
        [this, drive, done](Glib::RefPtr<Gio::AsyncResult>& r) {
            try {
                const Props p = props_of(m_bus->call_finish(r));
                if (!p.empty()) {
                    done(model::from_udisks_ata(intp(p, "SmartSupported"), intp(p, "SmartEnabled"),
                                                intp(p, "SmartFailing"), std::uint64_t(intp(p, "SmartPowerOnSeconds")),
                                                real(p, "SmartTemperature"), int(intp(p, "SmartNumAttributesFailing", -1)),
                                                int(intp(p, "SmartNumAttributesFailedInThePast", -1)),
                                                intp(p, "SmartNumBadSectors", -1), strp(p, "SmartSelftestStatus"),
                                                std::uint64_t(intp(p, "SmartUpdated"))));
                    return;
                }
            } catch (const Glib::Error&) {
                // not ATA: try NVMe
            }
            m_bus->call(drive, "org.freedesktop.DBus.Properties", "GetAll",
                tuple({s("org.freedesktop.UDisks2.NVMe.Controller")}),
                [this, drive, done](Glib::RefPtr<Gio::AsyncResult>& r2) {
                    Props p;
                    try { p = props_of(m_bus->call_finish(r2)); } catch (const Glib::Error&) {}
                    if (p.empty()) {
                        model::SmartData none;
                        none.source = "UDisks2";
                        none.why_none = "UDisks2 has no health record for this drive (it is neither SATA nor NVMe to it).";
                        done(none);
                        return;
                    }
                    auto warn = strv(p, "SmartCriticalWarning");
                    const auto hours = std::uint64_t(intp(p, "SmartPowerOnHours"));
                    const auto temp = unsigned(intp(p, "SmartTemperature"));
                    const auto self = strp(p, "SmartSelftestStatus");
                    const auto updated = std::uint64_t(intp(p, "SmartUpdated"));
                    m_bus->call(drive, "org.freedesktop.UDisks2.NVMe.Controller", "SmartGetAttributes",
                        tuple({m(VMap{})}),
                        [this, done, warn, hours, temp, self, updated](Glib::RefPtr<Gio::AsyncResult>& r3) {
                            std::map<std::string, std::uint64_t> attrs;
                            std::string why;
                            try {
                                for (const auto& [k, v] : props_of(m_bus->call_finish(r3)))
                                    if (auto n = whole(v)) attrs[k.raw()] = std::uint64_t(*n);
                            } catch (const Glib::Error& e) {
                                why = human(e);
                            }
                            auto sd = model::from_udisks_nvme(warn, hours, temp, attrs, self, updated);
                            if (!sd.available && !why.empty()) sd.why_none = why;
                            if (auto lg = log::get(log::Area::Io))
                                lg->info("health (nvme): updated={} hours={} attrs={} {}", updated, hours, attrs.size(), why);
                            done(sd);
                        },
                        kName, 20000);
                },
                kName, 10000);
        },
        kName, 10000);
}

void UDisks::run(std::shared_ptr<std::vector<Call>> calls, std::size_t i,
                 StepBegun begun, JobDone done) {
    if (i >= calls->size()) {
        if (auto lg = log::get(log::Area::Io)) lg->info("udisks: job done");
        done("", -1);
        return;
    }
    begun(int(i));
    const Call& c = (*calls)[i];
    if (auto lg = log::get(log::Area::Io)) lg->info("udisks: {}.{} on {}", c.iface, c.method, c.path);
    m_bus->call(c.path, c.iface, c.method, c.args,
                [this, calls, i, begun, done](Glib::RefPtr<Gio::AsyncResult>& r) {
                    try {
                        m_bus->call_finish(r);
                    } catch (const Glib::Error& e) {
                        const auto& c = (*calls)[i];
                        // Already unmounted (a retry after a partial unmount): that's the goal.
                        if (c.method == "Unmount" && std::string(e.what()).find("NotMounted") != std::string::npos) {
                            run(calls, i + 1, begun, done);
                            return;
                        }
                        if (auto lg = log::get(log::Area::Io))
                            lg->error("udisks: {} failed: {}", c.method, e.what());
                        done(human(e), int(i));
                        return;
                    }
                    run(calls, i + 1, begun, done);
                },
                kName, kLongTimeout, Gio::DBus::CallFlags::ALLOW_INTERACTIVE_AUTHORIZATION);
}

void UDisks::fstab_apply(const std::vector<model::FstabDraft::Change>& changes,
                         const std::vector<std::string>& blocks, StepBegun begun, JobDone done) {
    if (!m_bus) { done(m_error.empty() ? "UDisks2 is not reachable." : m_error, 0); return; }
    using K = model::FstabDraft::Change::Kind;
    auto calls = std::make_shared<std::vector<Call>>();
    for (std::size_t i = 0; i < changes.size(); ++i) {
        const auto& c = changes[i];
        const std::string path = model::udisks_block_path(i < blocks.size() ? blocks[i] : std::string{});
        const VMap none;
        switch (c.kind) {
            case K::Remove:
                calls->push_back({path, "org.freedesktop.UDisks2.Block", "RemoveConfigurationItem",
                                  tuple({fstab_item(*c.before), m(none)})});
                break;
            case K::Update:
                calls->push_back({path, "org.freedesktop.UDisks2.Block", "UpdateConfigurationItem",
                                  tuple({fstab_item(*c.before), fstab_item(*c.after), m(none)})});
                break;
            case K::Add:
                calls->push_back({path, "org.freedesktop.UDisks2.Block", "AddConfigurationItem",
                                  tuple({fstab_item(*c.after), m(none)})});
                break;
        }
        if (auto lg = log::get(log::Area::Io)) lg->info("fstab: {} (on {})", c.words(), path);
    }
    run(calls, 0, std::move(begun), std::move(done));
}

}  // namespace whip
