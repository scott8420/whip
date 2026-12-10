#include "Lsblk.hpp"
#include "model/Drives.hpp"

#include <glibmm/error.h>
#include <glibmm/spawn.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

#include <sys/utsname.h>
#include <unistd.h>

namespace whip {

std::string run_lsblk(const std::string& device, std::string& error) {
    error.clear();
    std::vector<std::string> argv{"lsblk", "-J", "-b", "-o", model::kLsblkColumns};
    if (!device.empty()) argv.push_back(device);
    std::string out, err;
    int status = 0;
    try {
        Glib::spawn_sync("", argv, Glib::SpawnFlags::SEARCH_PATH, {}, &out, &err, &status);
    } catch (const Glib::Error& e) {
        error = std::string("couldn't run lsblk: ") + e.what();
        return {};
    }
    if (status != 0) {
        error = "lsblk failed: " + (err.empty() ? "exit " + std::to_string(status) : err);
        return {};
    }
    return out;
}

model::KernelInfo read_kernel_info() {
    namespace fs = std::filesystem;
    model::KernelInfo k;
    k.page_size = ::sysconf(_SC_PAGESIZE);
    {
        std::ifstream f("/proc/filesystems");
        std::stringstream ss;
        ss << f.rdbuf();
        k.loaded = model::parse_proc_filesystems(ss.str());
    }
    utsname u{};
    if (::uname(&u) != 0) return k;
    const fs::path mods = fs::path("/lib/modules") / u.release;
    std::error_code ec;
    if (!fs::is_directory(mods, ec)) return k;
    k.modules_known = true;
    auto stem = [](std::string n) {
        n = n.substr(n.rfind('/') + 1);
        return n.substr(0, n.find(".ko"));
    };
    {
        std::ifstream f(mods / "modules.builtin");
        for (std::string line; std::getline(f, line);)
            if (line.find("kernel/fs/") != std::string::npos) k.modules.push_back(stem(line));
    }
    for (auto it = fs::recursive_directory_iterator(mods / "kernel/fs", ec); !ec && it != fs::recursive_directory_iterator();
         it.increment(ec))
        if (it->path().string().find(".ko") != std::string::npos) k.modules.push_back(stem(it->path().string()));
    return k;
}

}  // namespace whip
