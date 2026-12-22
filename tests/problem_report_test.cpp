// A problem report's parts (port/report): the issue link and its length, a log's start and end, a zip that reads back as it
// was written, and what goes into one and what does not. Argument: a folder for its files. From Holyland's
// tests/report_test.cpp (github.com/verdite-project/holyland, MIT).
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#include "report_bundle.hpp"
#include "report_link.hpp"
#include "zip_archive.hpp"

namespace {

int failed, checked;

void check(const char *what, bool ok) {
    checked++;
    if (!ok) {
        failed++;
        std::printf("FAIL %s\n", what);
    }
}

void links() {
    check("a Linux folder's link", report::file_link("/a b/c") == "file:///a%20b/c");
    check("a Windows folder's link", report::file_link("C:/Users/x") == "file:///C:/Users/x");
    check("url_encode keeps the unreserved", report::url_encode("a-Z_0.~") == "a-Z_0.~");
    check("url_encode escapes the rest", report::url_encode("a b\n&=é") == "a%20b%0A%26%3D%C3%A9");
    const std::string url = report::issue_url({"o/r", "", "", "", "line one\nline two"}, 8000);
    check("the form's link", url.rfind("https://github.com/o/r/issues/new?template=report.yml&details=line%20one%0Aline%20two&body=", 0) == 0);
    check("a plain issue's text too, for when the form is missing",
          url.find("&body=Please%20drag") != std::string::npos && url.find("%60%60%60%0Aline%20one%0Aline%20two") != std::string::npos);
    std::string long_details;
    for (int k = 0; k < 2000; k++)
        long_details += "detail line " + std::to_string(k) + "\n";
    const std::string cut = report::issue_url({"o/r", "Title", "what", "stage 12", long_details}, 4000);
    check("a long link is cut to fit", cut.size() <= 4000);
    check("the cut keeps the title and what happened",
          cut.find("&title=Title") != std::string::npos && cut.find("&what=what") != std::string::npos);
    check("the cut says so", cut.find(report::url_encode("(cut short")) != std::string::npos);
    check("the plain issue's text goes before the form's boxes",
          cut.find("&body=") == std::string::npos && cut.find("&where=stage%2012") != std::string::npos);
    const std::string roomy = report::issue_url({"o/r", "", "w", "stage 12", "d"}, 8000);
    check("with room, the plain text holds every box",
          roomy.find("&body=w%0A%0AWhere%3A%20stage%2012") != std::string::npos);
    const std::string tiny = report::issue_url({"o/r", "", std::string(3000, 'w'), "", long_details}, 300);
    check("what happened is cut last, and the link still fits", tiny.size() <= 300);
}

void logs() {
    const std::string text = "1\n2\n3\n4\n5\n6\n7\n8\n9\n";
    check("a short text stays whole", report::head_and_tail(text, 3, 100) == text);
    const std::string kept = report::head_and_tail(text, 2, 5);
    check("the head's lines and the tail from a line's start",
          kept.rfind("1\n2\n", 0) == 0 && kept.size() >= 4 && kept.substr(kept.size() - 4) == "8\n9\n");
    check("what was left out is said", kept.find("bytes left out") != std::string::npos);
}

void zips() {
    std::vector<report::ZipEntry> entries = {
        {"README.txt", {'h', 'i', '\n'}},
        {"logs/game.log", {}},
        {"empty.bin", {}},
    };
    for (int k = 0; k < 100000; k++)
        entries[1].data.push_back(std::uint8_t("[gs] a line of the log\n"[k % 23]));
    for (int k = 0; k < 5000; k++)
        entries.push_back({}), entries.back().name = "many/" + std::to_string(k), entries.back().data = {std::uint8_t(k)};
    const auto archive = report::zip_archive(entries, 1795000000);
    check("the archive is made", archive.has_value());
    if (!archive)
        return;
    const auto log_only = report::zip_archive({entries[1]}, 1795000000);
    check("the log is deflated", log_only && log_only->size() < entries[1].data.size() / 10);
    const auto back = report::zip_entries(*archive);
    check("it reads back", back.has_value() && back->size() == entries.size());
    bool same = back.has_value();
    for (size_t k = 0; same && k < entries.size(); k++)
        same = (*back)[k].name == entries[k].name && (*back)[k].data == entries[k].data;
    check("every entry as it was", same);
    std::vector<std::uint8_t> broken = *archive;
    broken[40] ^= 0xFF; // (in the first entry's data or header)
    check("a broken archive is refused", !report::zip_entries(broken).has_value());
}

void write(const std::filesystem::path &path, const std::string &text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

// A bundle: texts redacted, of the saves only the player's own bytes and within their budget
void bundles(const std::filesystem::path &folder) {
    namespace fs = std::filesystem;
    fs::remove_all(folder);
    const fs::path card = folder / "mc0", quick = folder / "quicksaves";
    write(card / "BISLUS-2001500" / "BISLUS-2001500", "save 0");
    write(card / "BISLUS-2001500" / "ETERNAL.ICO", "the disc's");
    write(card / "BISLUS-2001500" / "icon.sys", "the disc's");
    write(card / "BISLUS-2001507" / "BISLUS-2001507", std::string(9u << 20, 'x'));
    write(card / "BESLES-54321" / "BESLES-54321", "another game's");
    write(card / "BISLUS-2001503" / "icon.sys", "a save cut short");
    write(quick / "quick0.erquick", "quick 0");
    write(quick / "state0.erstate", "the game's memory");
    write(folder / "log.txt", "line from /home/ann\n");
    report::ReportBundle bundle({{"/home/ann", "~", false}});
    bundle.add_text("t.txt", "at /home/ann/x");
    check("a log is read", bundle.add_log("logs/log.txt", folder / "log.txt", 10, 100));
    check("a missing log says so", !bundle.add_log("logs/none.txt", folder / "none.txt", 10, 100));
    bundle.add_card("saves/mc0/", card);
    bundle.add_card("saves/mc1/", folder / "mc1"); // (none)
#ifdef _WIN32
    std::ofstream(quick / L"\xD800.erquick") << "a name that is no text"; // (left out; it ended the game)
#endif
    bundle.add_quick_saves("saves/quicksaves/", quick);
    const auto zip = bundle.write(folder / "out", "r");
    check("the bundle is written", zip.has_value() && fs::exists(*zip) && !fs::exists(folder / "out" / "r.zip.tmp"));
    if (!zip)
        return;
    const std::string text = report::read_text(*zip).value_or("");
    const std::vector<std::uint8_t> bytes(text.begin(), text.end());
    std::set<std::string> found;
    for (const report::ZipEntry &e : report::zip_entries(bytes).value_or(std::vector<report::ZipEntry>{}))
        found.insert(e.name + "=" + std::string(e.data.begin(), e.data.end()));
    check("these files and no other", found == std::set<std::string>{"t.txt=at ~/x", "logs/log.txt=line from ~\n",
                                                                     "saves/mc0/BISLUS-2001500/BISLUS-2001500=save 0",
                                                                     "saves/quicksaves/quick0.erquick=quick 0"});
    report::keep_link(*zip, "https://example.org/");
    check("the link is kept", report::read_text(folder / "out" / "r.zip.url.txt") == "https://example.org/\n");
    fs::remove_all(folder);
}

} // namespace

int main(int argc, char **argv) {
    links();
    logs();
    zips();
    bundles(argc > 1 ? argv[1] : "problem_report_test_files");
    std::printf("%d of %d checks failed\n", failed, checked);
    return failed == 0 ? 0 : 1;
}
