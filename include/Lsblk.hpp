#pragma once
#include "model/Format.hpp"

#include <string>

// Lsblk -- run `lsblk -J -b -o <model::kLsblkColumns> [device]` and return
// its JSON (the model parses it). Synchronous: lsblk reads sysfs and
// /proc/self/mountinfo and answers in milliseconds. `device` "" = every
// drive. On failure returns "" and says why in `error`.
//
// s003c: the Format dialog reads its drive AGAIN right before it unmounts
// (Scott: a second format without replugging failed to unmount -- the
// desktop had mounted the new filesystem after the first format, and the
// dialog was working from the reading taken before that).
namespace whip {

std::string run_lsblk(const std::string& device, std::string& error);

// s004a: what the running kernel can mount -- page size, /proc/filesystems,
// and the filesystem modules under /lib/modules/<release>/ (built in or not).
model::KernelInfo read_kernel_info();

}  // namespace whip
