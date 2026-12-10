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

}  // namespace whip
