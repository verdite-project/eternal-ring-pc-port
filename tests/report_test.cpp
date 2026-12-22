// The log's files (port/report/log_file.cpp) and what is taken out of them (port/report/redact.cpp). Argument: a folder
// for the files.
#include "redact.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "port/log_file.h"

// (crash.c's; they are not used here)
extern "C" int port_fiber_stack_has(const void *) { return 0; }
extern "C" long (*port_fiber_unhandled)(void *);
long (*port_fiber_unhandled)(void *);

namespace {

int failures;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #cond);                                                     \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

void set(const char *name, const char *value) {
#ifdef _WIN32
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}

std::string read(const std::filesystem::path &path) {
    std::ifstream file(path, std::ios::binary);
    std::stringstream all;
    all << file.rdbuf();
    return all.str();
}
bool has(const std::string &text, const char *part) { return text.find(part) != std::string::npos; }

void redacted() {
    using report::redact;
    const std::vector<report::Redaction> words = {
        {"C:\\Users\\Ann", "~", false}, {"C:\\Users\\Ann\\AppData\\Roaming\\eternal-ring", "<data folder>", false}, {"ann", "<user>", true}};
    CHECK(redact("read C:\\Users\\Ann\\AppData\\Roaming\\eternal-ring/settings.json", words) == "read <data folder>/settings.json");
    CHECK(redact("c:/users/ann/games/disc.iso", words) == "~/games/disc.iso");
    CHECK(redact("D:\\ann\\disc.iso", words) == "D:\\<user>\\disc.iso");
    CHECK(redact("the channel's planned", words) == "the channel's planned"); // (inside other words)
    CHECK(redact("ask bob.b@example.com.", words) == "ask <e-mail>.");
    CHECK(redact("", words).empty());
}

// This player's words, as the texts write them
void own_words() {
#ifdef _WIN32
    set("USERPROFILE", "C:\\Users\\annab");
#else
    set("USERPROFILE", "");
    set("HOME", "/home/annab");
#endif
    set("USERNAME", "annabel");
    set("USER", "annabel");
    const std::vector<report::Redaction> words = report::private_words("E:\\games\\er data");
    CHECK(report::redact("annabel at E:\\games\\er data\\x", words) == "<user> at <data folder>\\x");
    CHECK(report::redact("{\"disc\": \"E:\\\\games\\\\er data\\\\disc.iso\"}", words) ==
          "{\"disc\": \"<data folder>\\\\disc.iso\"}"); // (settings.json)
#ifdef _WIN32
    CHECK(report::redact("C:\\\\Users\\\\annab\\\\disc.iso", words) == "~\\\\disc.iso");
#else
    CHECK(report::redact("/home/annab/disc.iso", words) == "~/disc.iso");
#endif
    CHECK(report::redact("D:/annab/disc.iso", words) == "D:/<user>/disc.iso"); // (the home folder's name is another's)
}

void files(const std::filesystem::path &folder) {
    const std::string here = folder.string();
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    set("USERNAME", "annabel");
    set("USER", "annabel");
    for (int run = 1; run <= 2; run++) {
        CHECK(port_log_file_start(here.c_str()) == 1);
        CHECK(port_log_file_start(here.c_str()) == 0); // (once)
        port_log_file_add("said before");
        std::fprintf(stderr, "run %d in %s for annabel\n", run, here.c_str());
        std::fprintf(stderr, "half ");
        std::fprintf(stderr, "a line\n%s\nno end", std::string(20000, 'x').c_str());
        port_log_file_end();
        port_log_file_end(); // (as at the exit)
        std::fprintf(stderr, "(this line is not in the file)\n");
    }
    const std::string log = read(folder / PORT_LOG_FILE), before = read(folder / PORT_LOG_FILE_BEFORE);
    CHECK(has(log, "said before\n") && has(log, "run 2 in <data folder> for <user>\n") && has(log, " half a line\n"));
    CHECK(has(log, " no end\n") && !has(log, "not in the file") && !has(log, "annabel"));
    CHECK(has(before, "run 1 in") && !has(before, "run 2"));
}

} // namespace

int main(int argc, char **argv) {
    redacted();
    own_words();
    files(argc > 1 ? argv[1] : "report_test_files");
    CHECK(port_log_file_start("no/such/folder") == 0);
    std::printf(failures == 0 ? "report: ok\n" : "report: %d failed\n", failures);
    return failures != 0;
}
