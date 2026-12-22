// What a report says about this PC, a fact a line, without SDL or the game. Not redacted: the bundle (report_bundle.hpp)
// does that. From Holyland's port/report/pc_facts.hpp (github.com/verdite-project/holyland, MIT).
#pragma once

#include <filesystem>
#include <string>

namespace report {

// "System: ...\n" and on Linux "Session: ...\n" (Wayland or X11, the desktop, AppImage, Flatpak, gamescope); Wine
std::string os_facts();
// "CPU: <name> (<threads> threads; AVX2)\n"
std::string cpu_facts();
// "Memory: <total> MB, <free> MB free\n"
std::string memory_facts();
// "<what>: <MB> MB now, <MB> MB at most\n": this process's memory
std::string process_memory_facts(const char *what);
// "Free space in the data folder: <MB> MB\n"
std::string disk_facts(const std::filesystem::path &folder);

// This process's command line
std::string this_command_line();
// environment.txt: the command line given, and every variable set that changes the game, SDL, the Vulkan loader or a
// GPU driver
std::string environment_facts(const std::string &command_line);

} // namespace report
