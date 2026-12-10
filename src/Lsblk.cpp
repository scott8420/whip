#include "Lsblk.hpp"
#include "model/Drives.hpp"

#include <glibmm/error.h>
#include <glibmm/spawn.h>

#include <vector>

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

}  // namespace whip
