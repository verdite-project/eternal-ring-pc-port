// A report's files on their way into its zip: texts redacted as they come in, logs cut to their start and end, saves kept
// within a budget, then written as one zip. The menu's Report a Problem and the crash page's (problem_report.cpp) each
// fill one. From Holyland's port/report/report_bundle.hpp (github.com/verdite-project/holyland, MIT).
#pragma once

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "redact.hpp"
#include "zip_archive.hpp"

namespace report {

class ReportBundle {
public:
    explicit ReportBundle(std::vector<Redaction> words) : words_(std::move(words)) {
    }

    // A text, redacted
    void add_text(const std::string &name, std::string_view text);
    // A file as it is (a picture); false when it could not be read
    bool add_file(const std::string &name, const std::filesystem::path &path);
    // A text file's first head_lines lines and its last tail_bytes, redacted; false when it could not be read
    bool add_log(const std::string &name, const std::filesystem::path &path, std::size_t head_lines,
                 std::size_t tail_bytes);
    // A save as it is: nothing past 8 MB a file or 32 MB of saves in all
    void add_save(const std::string &name, const std::filesystem::path &path);
    // The memory card's saves of this game: of each its data file alone. The icon and its description beside it came from
    // the disc.
    void add_card(const std::string &prefix, const std::filesystem::path &card);
    // The quick saves in a folder; not the save states, which hold the disc's data
    void add_quick_saves(const std::string &prefix, const std::filesystem::path &folder);

    // The zip, written whole as <folder>/<stem>.zip (a .tmp put in place, the folder made): its path, or nullopt
    std::optional<std::filesystem::path> write(const std::filesystem::path &folder, const std::string &stem) const;

    std::string redacted(std::string_view text) const {
        return redact(text, words_);
    }

private:
    std::vector<Redaction> words_;
    std::vector<ZipEntry> entries_;
    std::uintmax_t save_bytes_ = 0;
};

// "20261124-153012", local time: a report's name
std::string report_timestamp();
// A file whole, or nullopt
std::optional<std::string> read_text(const std::filesystem::path &path);
// The file was written less than `age` ago
bool written_within(const std::filesystem::path &path, std::chrono::hours age);
// The link beside the zip, as <zip>.url.txt: for tests, and where no browser opens
void keep_link(const std::filesystem::path &zip, const std::string &url);

} // namespace report
