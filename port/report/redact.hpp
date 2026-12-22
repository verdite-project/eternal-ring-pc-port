// What keeps the player's own names out of the log and the problem report. From Holyland's port/report/report_text.hpp
// (github.com/verdite-project/holyland, MIT). No files, no system: tested in tests/report_test.cpp.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace report {

// A private word and what it becomes ("/home/ann" -> "~", "ann" -> "<user>")
struct Redaction {
    std::string word;
    std::string stand_in;
    bool whole_word; // only where no letter, digit or '_' touches it (a short user name inside other words stays)
};

// The text with each word replaced (the longest first, so a home folder goes before the user's name in it) and
// e-mail addresses as <e-mail>. Words compare without case, and '/' as '\': Windows' folders are written either way.
std::string redact(std::string_view text, const std::vector<Redaction> &words);

// This player's: the data folder, the home folder, the user's name and the computer's (not one that every such computer
// has, as "steamdeck" or "fedora")
std::vector<Redaction> private_words(const char *data_folder);

} // namespace report
