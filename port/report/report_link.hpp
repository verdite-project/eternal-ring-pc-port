// A report's link, which opens the repository's issue form filled in, and the parts of a long log that are kept. No files,
// no system: tested in tests/problem_report_test.cpp. From Holyland's port/report/report_text.hpp
// (github.com/verdite-project/holyland, MIT).
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace report {

// A value for a link's query: everything but letters, digits and -_.~ as %XX (UTF-8 bytes)
std::string url_encode(std::string_view text);

// The repository's issue form (.github/ISSUE_TEMPLATE/report.yml), its title and boxes filled in
struct IssueForm {
    std::string_view repository; // "owner/name"
    std::string_view title;
    std::string_view what;    // the form's "What happened"
    std::string_view where;   // the form's "Where in the game"
    std::string_view details; // the form's "Details"
};
// The form's link, at most max_bytes long. The boxes' texts also go in one as a plain issue's body, which GitHub shows
// when the form is not on the default branch. Cut to fit (each at a line's end, with a note): that body first, then
// Details, then Where, then What happened.
std::string issue_url(const IssueForm &form, std::size_t max_bytes);

// A local folder or file as a file:// link, each byte that needs it escaped ("/a b" -> "file:///a%20b";
// Windows' "C:/x" -> "file:///C:/x")
std::string file_link(std::string_view generic_path);

// The first head_lines lines and the last tail_bytes bytes (from a line's start) of a text, with a line saying how
// much was left out between; the text as it is when it is that short
std::string head_and_tail(std::string_view text, std::size_t head_lines, std::size_t tail_bytes);

} // namespace report
