#include "model/Iso.hpp"
#include "model/Format.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

// model/Iso.cpp -- SHA-256, checksum files, the ISO's header. No GTK.

namespace whip::model {

namespace {

constexpr std::uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

inline std::uint32_t rotr(std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool is_hex64(std::string_view s) {
    return s.size() == 64 && std::all_of(s.begin(), s.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)); });
}
std::string trim(std::string_view s) {
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return std::string(s.substr(a, b - a));
}

}  // namespace

Sha256::Sha256()
    : m_h{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19} {}

void Sha256::block(const std::uint8_t* p) {
    std::uint32_t w[64];
    for (int i = 0; i < 16; ++i)
        w[i] = std::uint32_t(p[4 * i]) << 24 | std::uint32_t(p[4 * i + 1]) << 16 | std::uint32_t(p[4 * i + 2]) << 8 | p[4 * i + 3];
    for (int i = 16; i < 64; ++i) {
        const std::uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const std::uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    std::uint32_t a = m_h[0], b = m_h[1], c = m_h[2], d = m_h[3], e = m_h[4], f = m_h[5], g = m_h[6], h = m_h[7];
    for (int i = 0; i < 64; ++i) {
        const std::uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
        const std::uint32_t ch = (e & f) ^ (~e & g);
        const std::uint32_t t1 = h + S1 + ch + K[i] + w[i];
        const std::uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
        const std::uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
        const std::uint32_t t2 = S0 + mj;
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    m_h[0] += a; m_h[1] += b; m_h[2] += c; m_h[3] += d; m_h[4] += e; m_h[5] += f; m_h[6] += g; m_h[7] += h;
}

void Sha256::update(const void* data, std::size_t n) {
    const auto* p = static_cast<const std::uint8_t*>(data);
    m_total += n;
    if (m_len) {
        const std::size_t take = std::min(n, 64 - m_len);
        std::memcpy(m_buf + m_len, p, take);
        m_len += take; p += take; n -= take;
        if (m_len == 64) { block(m_buf); m_len = 0; }
    }
    while (n >= 64) { block(p); p += 64; n -= 64; }
    if (n) { std::memcpy(m_buf, p, n); m_len = n; }
}

std::array<std::uint8_t, 32> Sha256::finish() {
    const std::uint64_t bits = m_total * 8;
    const std::uint8_t one = 0x80, zero = 0;
    update(&one, 1);
    while (m_len != 56) update(&zero, 1);
    std::uint8_t len[8];
    for (int i = 0; i < 8; ++i) len[i] = std::uint8_t(bits >> (56 - 8 * i));
    update(len, 8);
    std::array<std::uint8_t, 32> out{};
    for (int i = 0; i < 8; ++i)
        for (int j = 0; j < 4; ++j) out[std::size_t(4 * i + j)] = std::uint8_t(m_h[i] >> (24 - 8 * j));
    return out;
}

std::string Sha256::hex(const std::array<std::uint8_t, 32>& d) {
    static const char* x = "0123456789abcdef";
    std::string s;
    for (auto b : d) { s += x[b >> 4]; s += x[b & 15]; }
    return s;
}

std::vector<SumEntry> parse_checksums(std::string_view text) {
    std::vector<SumEntry> out;
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string_view::npos) end = text.size();
        const std::string line = trim(text.substr(at, end - at));
        at = end + 1;
        if (line.empty() || line[0] == '#' || line.rfind("-----", 0) == 0 || line.rfind("Hash:", 0) == 0) continue;
        // BSD: ALGO (name) = hex
        const auto open = line.find(" (");
        const auto close = line.rfind(") = ");
        if (open != std::string::npos && close != std::string::npos && close > open) {
            SumEntry e{line.substr(0, open), line.substr(open + 2, close - open - 2), lower(trim(line.substr(close + 4)))};
            for (auto& c : e.algo) c = char(std::toupper(static_cast<unsigned char>(c)));
            if (is_hex64(e.hex) && (e.algo == "SHA256" || e.algo == "SHA2-256")) { e.algo = "SHA256"; out.push_back(e); }
            continue;
        }
        // GNU: hex  name   (or hex *name)
        const auto sp = line.find(' ');
        if (sp == 64 && is_hex64(line.substr(0, 64))) {
            std::string name = trim(line.substr(65));
            if (!name.empty() && name[0] == '*') name.erase(0, 1);
            out.push_back({"", name, lower(line.substr(0, 64))});
        }
    }
    return out;
}

std::string find_sum(const std::vector<SumEntry>& sums, std::string_view iso_name) {
    for (const auto& e : sums) {
        std::string_view n = e.name;
        if (auto slash = n.rfind('/'); slash != std::string_view::npos) n = n.substr(slash + 1);
        if (n == iso_name) return e.hex;
    }
    return {};
}

bool is_checksum_name(std::string_view f) {
    const std::string n = lower(std::string(f));
    if (n.size() > 4 && (n.ends_with(".iso") || n.ends_with(".img") || n.ends_with(".asc") || n.ends_with(".sig") ||
                         n.ends_with(".sign") || n.ends_with(".gpg")))
        return false;
    return n.find("checksum") != std::string::npos || n.find("sha256sum") != std::string::npos ||
           n.ends_with(".sha256") || n == "sha256sums" || n.ends_with(".sha256.txt");
}

std::string sum_from_text(std::string_view text, std::string_view iso_name) {
    if (auto h = find_sum(parse_checksums(text), iso_name); !h.empty()) return h;
    return clean_sum(text);   // one bare sum, nothing else
}

std::string clean_sum(std::string_view pasted) {
    std::string s;
    for (char c : pasted)
        if (!std::isspace(static_cast<unsigned char>(c))) s += c;
    s = lower(s);
    if (s.rfind("sha256:", 0) == 0) s.erase(0, 7);
    return is_hex64(s) ? s : std::string{};
}

IsoInfo read_iso_header(std::string_view head, std::uint64_t size) {
    IsoInfo i;
    i.size = size;
    if (head.size() >= 512)
        i.hybrid = static_cast<unsigned char>(head[510]) == 0x55 && static_cast<unsigned char>(head[511]) == 0xAA;
    if (head.size() >= 520) i.gpt = head.substr(512, 8) == "EFI PART";
    if (head.size() >= 32768 + 72 && head.substr(32769, 5) == "CD001") {
        i.iso9660 = true;
        i.volume = trim(head.substr(32768 + 40, 32));
    }
    return i;
}

std::string iso_words(const IsoInfo& i) {
    std::string s = (i.volume.empty() ? std::string("An image") : i.volume) + ", " + human_size(i.size);
    if (i.hybrid)
        s += i.gpt ? ". A hybrid image: written to a stick, it boots on PCs (BIOS and UEFI)."
                   : ". A hybrid image: written to a stick, it boots on PCs.";
    else if (i.iso9660)
        s += ". Not a hybrid image: copied to a stick it won't boot. (Windows ISOs are like this; "
             "they need a Windows-specific tool.)";
    else
        s += ". It doesn't look like a CD/DVD image, but it can still be written byte for byte "
             "(a raw disk image, for example).";
    return s;
}

std::string iso_refuse(const Drive& d, const IsoInfo& i, bool allow_loop) {
    if (auto why = refuse(d, allow_loop); !why.empty()) return why;
    if (i.size == 0) return "The image is empty.";
    if (i.size > d.dev.size)
        return "The image is " + human_size(i.size) + "; this drive holds " + human_size(d.dev.size) + ".";
    return {};
}

std::string rate_words(double bps) {
    if (bps <= 0) return "--";
    if (bps >= 1e9) return std::to_string(int(std::round(bps / 1e8)) / 10) + "." + std::to_string(int(std::round(bps / 1e8)) % 10) + " GB/s";
    if (bps >= 1e6) return std::to_string(int(std::round(bps / 1e6))) + " MB/s";
    return std::to_string(int(std::round(bps / 1e3))) + " kB/s";
}

std::string eta_words(double s) {
    if (s < 0 || !std::isfinite(s)) return "--";
    const long t = long(std::round(s));
    if (t < 1) return "a moment";
    if (t < 60) return std::to_string(t) + " s";
    if (t < 3600) return std::to_string(t / 60) + " min " + std::to_string(t % 60) + " s";
    return std::to_string(t / 3600) + " h " + std::to_string((t % 3600) / 60) + " min";
}

const std::vector<IsoSource>& iso_sources() {
    static const std::vector<IsoSource> v = {
        {"Fedora Workstation", "GNOME, the usual pick (x86_64 for PCs)", "https://fedoraproject.org/workstation/download"},
        {"Fedora spins", "KDE Plasma and other desktops", "https://fedoraproject.org/spins/"},
        {"Ubuntu Desktop", "The most widely used Linux desktop", "https://ubuntu.com/download/desktop"},
        {"Debian", "Stable and conservative", "https://www.debian.org/download"},
        {"Linux Mint", "Friendly for people coming from Windows", "https://linuxmint.com/download.php"},
        {"openSUSE", "Tumbleweed (rolling) and Leap", "https://get.opensuse.org/"},
        {"Arch Linux", "Build it yourself", "https://archlinux.org/download/"},
        {"GParted Live", "Partition a PC's disks from a stick", "https://gparted.org/download.php"},
        {"Memtest86+", "Test a PC's memory", "https://www.memtest.org/"},
    };
    return v;
}

}  // namespace whip::model
