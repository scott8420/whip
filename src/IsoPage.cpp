#include "IsoPage.hpp"
#include "Log.hpp"
#include "Lsblk.hpp"
#include "UDisks.hpp"
#include "model/Format.hpp"

#include <giomm/file.h>
#include <glibmm/main.h>
#include <glibmm/markup.h>
#include <glibmm/miscutils.h>
#include <gtkmm/expander.h>
#include <gtkmm/filedialog.h>
#include <gtkmm/filefilter.h>
#include <gtkmm/linkbutton.h>
#include <gtkmm/stringlist.h>
#include <gtkmm/window.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>

#include <fcntl.h>
#include <unistd.h>

namespace whip {

namespace W = widgets;
namespace fs = std::filesystem;

// What a worker and the page share. The worker writes `done` as it goes and
// the rest once, before setting `finished`; the page reads the rest only
// after it sees `finished`.
struct IsoPage::Job {
    std::atomic<std::uint64_t> done{0};
    std::uint64_t              total = 0;
    std::atomic<bool>          cancel{false};
    std::atomic<bool>          finished{false};
    std::atomic<bool>          flushing{false};   // the last bytes are on their way to the stick
    std::string                error;     // "" = all well
    std::string                sum;       // the SHA-256 of what was hashed
    bool                       cancelled = false;
};

namespace {

constexpr std::size_t kChunk = 4u << 20;   // 4 MiB: big enough to be fast, small enough to cancel
constexpr std::size_t kAlign = 4096;       // O_DIRECT: buffer, offset and length

Gtk::Label* label(const std::string& name, const std::string& text, const char* cls = nullptr) {
    auto* l = Gtk::make_managed<W::Label>(W::unregistered, name, text);
    l->set_xalign(0);
    l->set_wrap(true);
    if (cls) l->add_css_class(cls);
    return l;
}

W::Box* card(const std::string& name, const std::string& step, const std::string& title) {
    auto* c = Gtk::make_managed<W::Box>(W::unregistered, name, Gtk::Orientation::VERTICAL, 8);
    c->add_css_class("card");
    auto* head = Gtk::make_managed<W::Box>(W::unregistered, name + ".head", Gtk::Orientation::HORIZONTAL, 10);
    head->append(*label(name + ".step", step, "card-big"));
    auto* t = label(name + ".title", title, "card-title");
    t->set_valign(Gtk::Align::CENTER);
    head->append(*t);
    c->append(*head);
    return c;
}

std::string errno_words(int e) { return std::strerror(e); }

// Hash a file. Runs on a worker thread.
void hash_file(std::shared_ptr<IsoPage::Job> job, std::string path) {
    model::Sha256 h;
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        job->error = "Couldn't open the image: " + errno_words(errno);
    } else {
        ::posix_fadvise(fd, 0, 0, POSIX_FADV_SEQUENTIAL);
        std::vector<char> buf(kChunk);
        for (;;) {
            if (job->cancel) { job->cancelled = true; break; }
            const ssize_t n = ::read(fd, buf.data(), buf.size());
            if (n < 0 && errno == EINTR) continue;
            if (n < 0) { job->error = "Couldn't read the image: " + errno_words(errno); break; }
            if (n == 0) break;
            h.update(buf.data(), std::size_t(n));
            job->done += std::uint64_t(n);
        }
        ::close(fd);
        if (job->error.empty() && !job->cancelled) job->sum = model::Sha256::hex(h.finish());
    }
    job->finished = true;
}

// Copy the image to the drive's fd (from UDisks2: O_WRONLY | O_EXCL, and
// synchronous). Hashes what it copies, so the read-back has something to
// compare with even when the image wasn't checked. Owns and closes `out`.
void write_image(std::shared_ptr<IsoPage::Job> job, std::string path, int out) {
    model::Sha256 h;
    const int in = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (in < 0) {
        job->error = "Couldn't open the image: " + errno_words(errno);
    } else {
        ::posix_fadvise(in, 0, 0, POSIX_FADV_SEQUENTIAL);
        std::vector<char> buf(kChunk);
        for (;;) {
            if (job->cancel) { job->cancelled = true; break; }
            ssize_t n = ::read(in, buf.data(), buf.size());
            if (n < 0 && errno == EINTR) continue;
            if (n < 0) { job->error = "Couldn't read the image: " + errno_words(errno); break; }
            if (n == 0) break;
            h.update(buf.data(), std::size_t(n));
            std::size_t off = 0;
            while (off < std::size_t(n)) {
                const ssize_t w = ::write(out, buf.data() + off, std::size_t(n) - off);
                if (w < 0 && errno == EINTR) continue;
                if (w < 0) {
                    job->error = errno == ENOSPC
                        ? "The stick filled up before the image ended: it is smaller than it says."
                        : "Writing to the stick failed: " + errno_words(errno) +
                          ". The stick may be failing, or it was pulled out.";
                    break;
                }
                off += std::size_t(w);
                job->done += std::uint64_t(w);
            }
            if (!job->error.empty()) break;
        }
        ::close(in);
    }
    // Everything onto the stick, then out of the page cache so the read-back
    // reads the stick and not memory.
    job->flushing = true;
    if (::fsync(out) != 0 && job->error.empty() && !job->cancelled)
        job->error = "The stick didn't take the last of the data: " + errno_words(errno) + ".";
    ::posix_fadvise(out, 0, 0, POSIX_FADV_DONTNEED);
    ::close(out);
    if (job->error.empty() && !job->cancelled) job->sum = model::Sha256::hex(h.finish());
    job->finished = true;
}

// Read the first `job->total` bytes of the drive back and hash them. The fd
// may be O_DIRECT, so the buffer, offsets and lengths are 4 KiB-aligned and
// only the bytes wanted are hashed. Owns and closes `fd`.
void read_back(std::shared_ptr<IsoPage::Job> job, int fd) {
    model::Sha256 h;
    void* mem = std::aligned_alloc(kAlign, kChunk);
    if (!mem) {
        job->error = "Out of memory.";
    } else {
        auto* buf = static_cast<char*>(mem);
        std::uint64_t left = job->total;
        while (left > 0) {
            if (job->cancel) { job->cancelled = true; break; }
            const std::size_t want = std::size_t(std::min<std::uint64_t>(left, kChunk));
            const std::size_t ask = (want + kAlign - 1) / kAlign * kAlign;
            const ssize_t n = ::read(fd, buf, ask);
            if (n < 0 && errno == EINTR) continue;
            if (n < 0) { job->error = "Reading the stick back failed: " + errno_words(errno) + "."; break; }
            if (n == 0) { job->error = "The stick ended before the image did."; break; }
            const std::size_t use = std::min<std::size_t>(std::size_t(n), want);
            h.update(buf, use);
            left -= use;
            job->done += use;
            if (std::size_t(n) < ask && left > 0 && std::size_t(n) % kAlign != 0) {
                job->error = "The stick returned a short read.";
                break;
            }
        }
        std::free(mem);
    }
    ::close(fd);
    if (job->error.empty() && !job->cancelled) job->sum = model::Sha256::hex(h.finish());
    job->finished = true;
}

}  // namespace

IsoPage::IsoPage(std::function<UDisks&()> udisks)
    : W::Box("iso.page", Gtk::Orientation::VERTICAL, 6),
      m_udisks(std::move(udisks)),
      m_title("iso.title", "Write an ISO"),
      m_sub("iso.sub", "Make a bootable USB stick from a downloaded image: choose it, check it, "
                       "write it, and Whip reads it back to make sure the stick holds what was written."),
      m_scroll("iso.scroll"),
      m_list("iso.list", Gtk::Orientation::VERTICAL, 16),
      m_pick("iso.pick", "Choose an image…"),
      m_iso_label("iso.file", "No image chosen."),
      m_iso_words("iso.words"),
      m_sum_words("iso.sum.words", "Choose an image first."),
      m_sum_entry("iso.sum.entry"),
      m_check("iso.sum.check", "Check"),
      m_drive_words("iso.drive.words"),
      m_write("iso.write", "Write"),
      m_phase_words("iso.phase"),
      m_rate_words("iso.rate"),
      m_cancel("iso.cancel", "Cancel"),
      m_result("iso.result") {
    set_margin_top(18);
    auto* top = Gtk::make_managed<W::Box>(W::unregistered, "iso.top", Gtk::Orientation::VERTICAL, 2);
    m_title.add_css_class("hero-title");
    m_title.set_xalign(0);
    m_sub.add_css_class("hero-sub");
    m_sub.set_xalign(0);
    m_sub.set_wrap(true);
    top->append(m_title);
    top->append(m_sub);
    top->set_margin_start(32);
    top->set_margin_end(32);
    top->set_margin_bottom(8);
    append(*top);

    // 1. the image
    auto* c1 = card("iso.c1", "1", "The image");
    auto* row1 = Gtk::make_managed<W::Box>(W::unregistered, "iso.c1.row", Gtk::Orientation::HORIZONTAL, 12);
    m_pick.add_css_class("ghost");
    m_pick.signal_clicked().connect(sigc::mem_fun(*this, &IsoPage::choose_iso));
    row1->append(m_pick);
    m_iso_label.set_xalign(0);
    m_iso_label.set_hexpand(true);
    m_iso_label.set_ellipsize(Pango::EllipsizeMode::MIDDLE);
    m_iso_label.set_selectable(true);
    row1->append(m_iso_label);
    c1->append(*row1);
    m_iso_words.set_xalign(0);
    m_iso_words.set_wrap(true);
    m_iso_words.add_css_class("dim");
    m_iso_words.set_visible(false);   // until there is an image
    c1->append(m_iso_words);
    m_list.append(*c1);

    // 2. check it
    auto* c2 = card("iso.c2", "2", "Check it");
    m_sum_words.set_xalign(0);
    m_sum_words.set_wrap(true);
    c2->append(m_sum_words);
    auto* row2 = Gtk::make_managed<W::Box>(W::unregistered, "iso.c2.row", Gtk::Orientation::HORIZONTAL, 12);
    m_sum_entry.set_placeholder_text("Or paste the SHA-256 from the download page");
    m_sum_entry.set_hexpand(true);
    m_sum_entry.signal_changed().connect(sigc::mem_fun(*this, &IsoPage::on_sum_edited));
    m_sum_entry.signal_activate().connect([this] { if (m_check.get_sensitive()) start_hash(); });
    row2->append(m_sum_entry);
    m_check.add_css_class("ghost");
    m_check.signal_clicked().connect(sigc::mem_fun(*this, &IsoPage::start_hash));
    row2->append(m_check);
    c2->append(*row2);
    m_list.append(*c2);

    // 3. the stick
    auto* c3 = card("iso.c3", "3", "The stick");
    m_drive_list = Gtk::make_managed<Gtk::DropDown>(Gtk::StringList::create({}));
    m_drive_list->set_name("iso.drive");
    m_drive_list->property_selected().signal_changed().connect([this] {
        m_sure.set_active(false);
        update();
    });
    c3->append(*m_drive_list);
    m_drive_words.set_xalign(0);
    m_drive_words.set_wrap(true);
    c3->append(m_drive_words);
    m_sure.set_name("iso.sure");
    m_sure.signal_toggled().connect(sigc::mem_fun(*this, &IsoPage::update));
    c3->append(m_sure);
    m_list.append(*c3);

    // 4. write
    auto* c4 = card("iso.c4", "4", "Write");
    auto* row4 = Gtk::make_managed<W::Box>(W::unregistered, "iso.c4.row", Gtk::Orientation::HORIZONTAL, 12);
    m_write.add_css_class("act");
    m_write.signal_clicked().connect(sigc::mem_fun(*this, &IsoPage::start_write));
    row4->append(m_write);
    m_phase_words.set_xalign(0);
    m_phase_words.set_hexpand(true);
    m_phase_words.set_wrap(true);
    row4->append(m_phase_words);
    m_cancel.add_css_class("ghost");
    m_cancel.set_visible(false);
    m_cancel.signal_clicked().connect([this] {
        if (m_job) m_job->cancel = true;
        m_cancel.set_sensitive(false);
    });
    row4->append(m_cancel);
    c4->append(*row4);
    m_bar.set_name("iso.bar");
    m_bar.set_visible(false);
    c4->append(m_bar);
    m_rate_words.set_xalign(0);
    m_rate_words.add_css_class("dim");
    m_rate_words.set_visible(false);
    c4->append(m_rate_words);
    m_result.set_xalign(0);
    m_result.set_wrap(true);
    m_result.set_selectable(true);
    m_result.set_visible(false);
    c4->append(m_result);
    m_list.append(*c4);

    // Where to get one.
    auto* get = Gtk::make_managed<W::Expander>(W::unregistered, "iso.get", "Get an ISO");
    auto* gl = Gtk::make_managed<W::Box>(W::unregistered, "iso.get.list", Gtk::Orientation::VERTICAL, 4);
    gl->append(*label("iso.get.note",
        "The official download pages. Get the image and its CHECKSUM or SHA256SUMS file into the same "
        "folder, and step 2 finds the sum by itself. For a PC, pick the x86_64 (amd64) image; this "
        "Mac can write it but can't start from it.", "dim"));
    int i = 0;
    for (const auto& s : model::iso_sources()) {
        const std::string nm = "iso.get." + std::to_string(i++);
        auto* row = Gtk::make_managed<W::Box>(W::unregistered, nm, Gtk::Orientation::HORIZONTAL, 8);
        auto* link = Gtk::make_managed<Gtk::LinkButton>(s.url, s.name);
        link->set_name(nm + ".link");
        link->set_tooltip_text(s.url);
        link->set_size_request(190, -1);
        link->set_halign(Gtk::Align::START);
        if (auto* l = dynamic_cast<Gtk::Label*>(link->get_child())) l->set_xalign(0);
        row->append(*link);
        auto* what = label(nm + ".what", s.what, "dim");
        what->set_valign(Gtk::Align::CENTER);
        what->set_hexpand(true);
        row->append(*what);
        gl->append(*row);
    }
    get->set_child(*gl);
    m_list.append(*get);

    m_list.set_margin_start(28);
    m_list.set_margin_end(28);
    m_list.set_margin_bottom(28);
    m_scroll.set_child(m_list);
    m_scroll.set_vexpand(true);
    m_scroll.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    append(m_scroll);
    update();
}

IsoPage::~IsoPage() {
    m_poll.disconnect();
    if (m_job) m_job->cancel = true;
    if (m_worker.joinable()) m_worker.join();
}

// ── the image ──────────────────────────────────────────────────────────────

void IsoPage::choose_iso() {
    auto dlg = Gtk::FileDialog::create();
    dlg->set_title("Choose an image to write");
    auto filters = Gio::ListStore<Gtk::FileFilter>::create();
    auto isos = Gtk::FileFilter::create();
    isos->set_name("Disk images (.iso, .img)");
    for (const char* p : {"*.iso", "*.ISO", "*.img", "*.IMG", "*.raw"}) isos->add_pattern(p);
    filters->append(isos);
    auto all = Gtk::FileFilter::create();
    all->set_name("All files");
    all->add_pattern("*");
    filters->append(all);
    dlg->set_filters(filters);
    if (!m_iso_path.empty())
        dlg->set_initial_folder(Gio::File::create_for_path(fs::path(m_iso_path).parent_path().string()));
    else if (auto dl = Glib::get_user_special_dir(Glib::UserDirectory::DOWNLOAD); !dl.empty())
        dlg->set_initial_folder(Gio::File::create_for_path(dl));
    auto* win = dynamic_cast<Gtk::Window*>(get_root());
    if (!win) return;
    dlg->open(*win, [this, dlg](Glib::RefPtr<Gio::AsyncResult>& r) {
        try {
            if (auto f = dlg->open_finish(r)) load_iso(f->get_path());
        } catch (const Glib::Error&) {
            // dismissed
        }
    });
}

void IsoPage::load_iso(const std::string& path) {
    if (m_job) return;
    m_iso_path = path;
    m_iso_name = fs::path(path).filename().string();
    m_expected.clear();
    m_expected_from.clear();
    m_file_sum.clear();
    m_checked_ok = false;
    m_result.set_visible(false);
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    std::string head(32768 + 2048, '\0');
    {
        std::ifstream in(path, std::ios::binary);
        in.read(head.data(), std::streamsize(head.size()));
        head.resize(std::size_t(std::max<std::streamsize>(0, in.gcount())));
    }
    m_info = model::read_iso_header(head, ec ? 0 : size);
    m_iso_label.set_text(m_iso_name);
    m_iso_label.set_tooltip_text(path);
    m_iso_words.set_text(model::iso_words(m_info));
    m_iso_words.set_visible(true);
    m_iso_words.remove_css_class("note");
    if (!m_info.hybrid) m_iso_words.add_css_class("note");
    if (auto lg = log::get(log::Area::Io))
        lg->info("iso: {} ({} bytes, volume \"{}\", hybrid={}, gpt={})", path, m_info.size, m_info.volume,
                 m_info.hybrid, m_info.gpt);
    m_sum_entry.set_text("");
    // Which sticks can take it depends on its size.
    if (m_pending_set) set_drives(std::vector<model::Drive>(m_pending), m_allow_loop);
    look_for_sum();
    update();
}

// A CHECKSUM / SHA256SUMS file next to the image holding its name: use it,
// and check straight away (the user came here to write; the check is
// a minute at most).
void IsoPage::look_for_sum() {
    const fs::path dir = fs::path(m_iso_path).parent_path();
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        if (!e.is_regular_file(ec)) continue;
        const std::string n = e.path().filename().string();
        if (!model::is_checksum_name(n) || e.file_size(ec) > (1u << 20)) continue;
        std::ifstream in(e.path(), std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (auto sum = model::sum_from_text(text, m_iso_name); !sum.empty()) {
            m_expected = sum;
            m_expected_from = n;
            break;
        }
    }
    if (m_expected.empty()) {
        show_verdict();
    } else {
        show_sum("Found its sum in " + m_expected_from + ". Checking…", "");
        if (auto lg = log::get(log::Area::Io)) lg->info("iso: sum from {}", m_expected_from);
        start_hash();
    }
}

void IsoPage::on_sum_edited() {
    if (m_job) return;
    const std::string raw = m_sum_entry.get_text();
    const std::string s = model::clean_sum(raw);
    // A pasted sum replaces any earlier pasted one; a CHECKSUM file's stays
    // until a valid sum is pasted over it.
    if (m_expected_from == "the pasted sum" && s != m_expected) {
        m_expected.clear();
        m_expected_from.clear();
        m_checked_ok = false;
    }
    if (!s.empty()) {
        m_expected = s;
        m_expected_from = "the pasted sum";
    }
    if (!raw.empty() && s.empty())
        show_sum("That isn't a SHA-256 sum (64 letters and digits, 0-9 and a-f).", "note");
    else
        show_verdict();
    update();
}

// The check's answer, from what is known: the image's sum (if hashed) and
// the maker's (if found or pasted).
void IsoPage::show_verdict() {
    if (m_iso_path.empty()) { show_sum("Choose an image first.", ""); return; }
    if (m_file_sum.empty()) {
        if (m_expected.empty())
            show_sum("No CHECKSUM or SHA256SUMS file with this image's name is next to it. Paste the SHA-256 "
                     "from the download page to check it, or write it unchecked.", "");
        else
            show_sum("Press Check to compare it with " + m_expected_from + ".", "");
        return;
    }
    m_checked_ok = !m_expected.empty() && m_file_sum == m_expected;
    if (m_expected.empty())
        show_sum("Its SHA-256 is " + m_file_sum + ". Compare it with the download page, or paste the page's sum above.", "");
    else if (m_checked_ok)
        show_sum("It matches " + m_expected_from + ": this is the image its makers published.", "ok");
    else
        show_sum("It does NOT match " + m_expected_from + ". The download is damaged or isn't the file the sum "
                 "is for. Download it again.", "stop");
}

void IsoPage::show_sum(const std::string& words, const std::string& css) {
    for (const char* c : {"ok", "note", "stop"}) m_sum_words.remove_css_class(c);
    if (!css.empty()) m_sum_words.add_css_class(css);
    m_sum_words.set_text(words);
}

void IsoPage::start_hash() {
    if (m_job || m_iso_path.empty()) return;
    if (m_expected.empty()) {
        if (auto s = model::clean_sum(std::string(m_sum_entry.get_text())); !s.empty()) {
            m_expected = s;
            m_expected_from = "the pasted sum";
        }
    }
    m_job = std::make_shared<Job>();
    m_job->total = m_info.size;
    if (m_worker.joinable()) m_worker.join();
    m_worker = std::thread(hash_file, m_job, m_iso_path);
    set_phase(Phase::Hashing, "Checking the image…");
}

// ── the drives ─────────────────────────────────────────────────────────────

void IsoPage::set_drives(const std::vector<model::Drive>& drives, bool allow_loop) {
    m_allow_loop = allow_loop;
    if (m_job && m_phase != Phase::Hashing) {   // a write runs: keep the list still
        m_pending = drives;
        m_pending_set = true;
        return;
    }
    m_pending = drives;      // kept so a new image (another size) can re-judge
    m_pending_set = true;
    std::string keep;
    if (const auto* d = chosen()) keep = d->dev.path;
    if (!m_want_path.empty()) keep = m_want_path;
    m_targets.clear();
    m_refused.clear();
    model::IsoInfo any = m_info;
    if (any.size == 0) any.size = 1;   // no image yet: judge the drive alone
    for (const auto& d : drives) {
        if (!model::shown(d, allow_loop)) continue;
        if (auto why = model::iso_refuse(d, any, allow_loop); why.empty()) m_targets.push_back(d);
        else if (model::refuse(d, allow_loop).empty()) m_refused.push_back(d.dev.name + ": " + why);
    }
    std::vector<Glib::ustring> names;
    guint sel = GTK_INVALID_LIST_POSITION;
    for (std::size_t i = 0; i < m_targets.size(); ++i) {
        const auto& d = m_targets[i];
        names.push_back(model::drive_title(d) + "  —  " + d.dev.path + ", " + model::human_size(d.dev.size));
        if (d.dev.path == keep) sel = guint(i);
    }
    m_drive_list->set_model(Gtk::StringList::create(names));
    if (sel != GTK_INVALID_LIST_POSITION) {
        m_drive_list->set_selected(sel);
        if (keep == m_want_path) m_want_path.clear();
    } else if (!m_targets.empty()) {
        m_drive_list->set_selected(0);
    }
    update();
}

void IsoPage::preselect(const std::string& drive_path) {
    m_want_path = drive_path;
    if (m_pending_set && !m_job) set_drives(m_pending, m_allow_loop);
}

const model::Drive* IsoPage::chosen() const {
    if (!m_drive_list) return nullptr;
    const guint i = m_drive_list->get_selected();
    return i < m_targets.size() ? &m_targets[i] : nullptr;
}

void IsoPage::update() {
    const bool running = bool(m_job);
    const auto* d = chosen();
    std::string words;
    if (m_targets.empty()) {
        words = "No USB stick to write to. Plug one in: it appears here by itself.";
        if (!m_refused.empty()) {
            words += " Left out:";
            for (const auto& r : m_refused) words += "\n  " + r;
        }
    } else if (d) {
        std::string erase;
        const auto parts = d->partitions();
        if (!parts.empty())
            for (const auto* p : parts) erase += "\n  " + model::erase_line(*p);
        else if (!d->dev.fstype.empty())
            erase = "\n  " + model::erase_line(d->dev);
        words = erase.empty() ? "The stick looks blank." : "Everything on it is erased:" + erase;
        if (!m_iso_path.empty())
            if (auto why = model::iso_refuse(*d, m_info, m_allow_loop); !why.empty()) words = why;
    }
    m_drive_words.set_text(words);
    m_sure.set_label(d ? "I understand: everything on " + model::drive_title(*d) + " (" + d->dev.path +
                             ") is erased, and it can't be undone."
                       : "I understand: everything on the stick is erased.");
    m_sure.set_sensitive(!running && d);
    m_drive_list->set_sensitive(!running);
    m_pick.set_sensitive(!running);
    m_sum_entry.set_sensitive(!running && !m_iso_path.empty());
    m_check.set_sensitive(!running && !m_iso_path.empty() && m_file_sum.empty());
    const bool mismatch = !m_file_sum.empty() && !m_expected.empty() && !m_checked_ok;
    const bool ok = !running && !m_iso_path.empty() && d && m_sure.get_active() && !mismatch &&
                    model::iso_refuse(*d, m_info, m_allow_loop).empty();
    m_write.set_sensitive(ok);
    if (!running) {
        if (m_iso_path.empty()) m_phase_words.set_text("Choose an image and a stick.");
        else if (!d) m_phase_words.set_text("Choose a stick.");
        else if (mismatch) m_phase_words.set_text("The image failed its check; download it again.");
        else if (!m_sure.get_active()) m_phase_words.set_text("Tick the box above to write.");
        else m_phase_words.set_text(m_checked_ok ? "Ready. The image is checked."
                                                 : "Ready. The image is not checked against its maker's sum.");
    }
}

// ── writing ────────────────────────────────────────────────────────────────

void IsoPage::start_write() {
    const auto* d = chosen();
    if (m_job || !d || m_iso_path.empty()) return;
    // A fresh reading of this one drive: the desktop may have mounted it,
    // and the stick may even be a different one by now.
    std::string error;
    auto fresh = model::parse_lsblk(run_lsblk(d->dev.path, error), &error);
    const model::Drive* now = nullptr;
    for (const auto& f : fresh)
        if (f.dev.path == d->dev.path) now = &f;
    if (!now) { finish("stop", "The stick is gone (" + (error.empty() ? d->dev.path : error) + ")."); return; }
    if (now->serial != d->serial || now->dev.size != d->dev.size) {
        finish("stop", "A different stick is at " + d->dev.path + " now. Choose it again.");
        return;
    }
    if (auto why = model::iso_refuse(*now, m_info, m_allow_loop); !why.empty()) { finish("stop", why); return; }
    std::vector<std::string> mounted;
    std::function<void(const model::Volume&)> walk = [&](const model::Volume& v) {
        for (const auto& c : v.children) walk(c);
        if (!v.mounts.empty()) mounted.push_back(v.name);
    };
    walk(now->dev);
    m_drive_block = now->dev.name;
    m_drive_title = model::drive_title(*now);
    m_written_sum.clear();
    m_result.set_visible(false);
    if (auto lg = log::get(log::Area::Io))
        lg->info("iso: write {} -> {} ({} bytes, {} mounted)", m_iso_path, now->dev.path, m_info.size, mounted.size());
    // A Job with nothing running yet holds the page still while polkit asks.
    m_job = std::make_shared<Job>();
    set_phase(Phase::Opening, "Asking for permission to write to " + now->dev.path + "…");
    m_udisks().open_for_write(m_drive_block, mounted, [this](std::string err, int fd) {
        opened_for_write(std::move(err), fd);
    });
}

void IsoPage::opened_for_write(std::string err, int fd) {
    if (!err.empty()) {
        m_job.reset();
        set_phase(Phase::Idle, "");
        finish("stop", "Nothing was written. " + err);
        return;
    }
    m_job = std::make_shared<Job>();
    m_job->total = m_info.size;
    if (m_worker.joinable()) m_worker.join();
    m_worker = std::thread(write_image, m_job, m_iso_path, fd);
    set_phase(Phase::Writing, "Writing…");
}

void IsoPage::opened_for_read(std::string err, int fd) {
    if (!err.empty()) {
        m_job.reset();
        set_phase(Phase::Idle, "");
        finish("note", "Written, but not read back: " + err + ". It will probably boot; to be sure, write it again.");
        m_sig_done.emit();
        return;
    }
    m_job = std::make_shared<Job>();
    m_job->total = m_info.size;
    if (m_worker.joinable()) m_worker.join();
    m_worker = std::thread(read_back, m_job, fd);
    set_phase(Phase::Verifying, "Reading it back…");
}

void IsoPage::set_phase(Phase p, const std::string& words) {
    m_phase = p;
    m_phase_start = std::chrono::steady_clock::now();
    const bool shows_bar = p == Phase::Hashing || p == Phase::Writing || p == Phase::Verifying;
    m_bar.set_visible(shows_bar || p == Phase::Opening || p == Phase::Reopening);
    m_bar.set_fraction(0);
    m_rate_words.set_visible(shows_bar);
    m_rate_words.set_text("");
    m_cancel.set_visible(shows_bar);
    m_cancel.set_sensitive(true);
    m_cancel.set_label(p == Phase::Verifying ? "Skip the check" : "Cancel");
    if (!words.empty()) m_phase_words.set_text(words);
    m_poll.disconnect();
    if (p != Phase::Idle) m_poll = Glib::signal_timeout().connect(sigc::mem_fun(*this, &IsoPage::tick), 150);
    update();
}

bool IsoPage::tick() {
    if (!m_job) return false;
    if (m_phase == Phase::Opening || m_phase == Phase::Reopening) { m_bar.pulse(); return true; }
    if (m_job->finished) { job_finished(); return false; }
    const double done = double(m_job->done.load());
    const double total = double(std::max<std::uint64_t>(1, m_job->total));
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_phase_start).count();
    m_bar.set_fraction(std::min(1.0, done / total));
    const char* what = m_phase == Phase::Hashing ? "Checking" : m_phase == Phase::Writing ? "Writing" : "Reading back";
    if (m_phase == Phase::Writing && m_job->flushing) {
        m_phase_words.set_text("Finishing: the last of it is going onto the stick…");
        m_bar.pulse();
    } else {
        m_phase_words.set_text(std::string(what) + " " + model::human_size(std::uint64_t(done)) + " of " +
                               model::human_size(std::uint64_t(total)));
    }
    if (secs > 1.0 && done > 0) {
        const double rate = done / secs;
        m_rate_words.set_text(model::rate_words(rate) + ", about " + model::eta_words((total - done) / rate) + " left");
    }
    return true;
}

void IsoPage::job_finished() {
    auto job = m_job;
    if (m_worker.joinable()) m_worker.join();
    m_poll.disconnect();
    const Phase was = m_phase;
    if (auto lg = log::get(log::Area::Io))
        lg->info("iso: phase {} ended: error=\"{}\" cancelled={} sum={}", int(was), job->error, job->cancelled, job->sum);

    if (was == Phase::Hashing) {
        m_job.reset();
        set_phase(Phase::Idle, "");
        if (job->cancelled) { show_sum("Check stopped. Press Check to start it again.", "note"); update(); return; }
        if (!job->error.empty()) { show_sum(job->error, "stop"); update(); return; }
        m_file_sum = job->sum;
        show_verdict();
        update();
        return;
    }

    if (was == Phase::Writing) {
        if (job->cancelled || !job->error.empty()) {
            m_job.reset();
            set_phase(Phase::Idle, "");
            finish(job->cancelled ? "note" : "stop",
                   job->cancelled ? "Stopped after " + model::human_size(job->done) + ". The stick is only partly "
                                    "written: write it again, or format it to use it for files."
                                  : job->error);
            m_sig_done.emit();
            return;
        }
        m_written_sum = job->sum;
        // The image changed since it was checked? Say so rather than pass it.
        if (!m_file_sum.empty() && m_file_sum != m_written_sum) m_checked_ok = false;
        m_job = std::make_shared<Job>();
        set_phase(Phase::Reopening, "Written. Opening the stick to read it back…");
        m_udisks().open_for_read(m_drive_block, [this](std::string err, int fd) { opened_for_read(std::move(err), fd); });
        return;
    }

    // Verifying.
    m_job.reset();
    set_phase(Phase::Idle, "");
    if (job->cancelled) {
        finish("note", "Written; the read-back was skipped. It will probably boot.");
    } else if (!job->error.empty()) {
        finish("stop", job->error + " The stick may be failing or fake (smaller than it says).");
    } else if (job->sum != m_written_sum) {
        finish("stop", "The stick doesn't hold what was written: reading it back gave different bytes. It is "
                       "failing, or a fake that claims more space than it has. Don't trust it with this image.");
    } else {
        std::string s = "Done. " + m_drive_title + " holds " + m_iso_name + ", read back and identical";
        if (m_checked_ok) s += ", and the image matched " + m_expected_from + ".";
        else s += ". (The image itself wasn't checked against its maker's sum.)";
        s += " Unplug it and start the PC from it (usually F12, F11, F8 or Esc at power-on for the boot menu).";
        finish("ok", s);
    }
    m_sig_done.emit();
}

void IsoPage::finish(const std::string& css, const std::string& words) {
    for (const char* c : {"ok", "note", "stop"}) m_result.remove_css_class(c);
    m_result.add_css_class(css);
    m_result.set_text(words);
    m_result.set_visible(true);
    m_sure.set_active(false);
    if (auto lg = log::get(log::Area::Io)) lg->info("iso: result ({}): {}", css, words);
    update();
    if (m_pending_set && !m_job) set_drives(m_pending, m_allow_loop);
}

}  // namespace whip
