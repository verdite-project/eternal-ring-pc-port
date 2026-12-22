// A crash (port/platform/crash.c): this program starts itself, that run crashes, and what the crash starts is this program
// again with the same arguments and the words for the page. Nothing is shown. Argument: a folder for the files.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

#include "port/crash.h"
#include "port/log_file.h"

extern "C" int port_fiber_stack_has(const void *) { return 0; }

namespace {

int failures;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #cond);                                                     \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

std::string read(const std::filesystem::path &path) {
    std::ifstream file(path, std::ios::binary);
    std::stringstream all;
    all << file.rdbuf();
    return all.str();
}

// (volatile itself: a compiler that knows it is null may drop the write, and gcc did)
int *volatile nowhere = nullptr;

void crash() { *nowhere = 1; }

// The run that crashes. How: "no-page" as in a test's run, "page" as in a player's; "busy" with threads that allocate and
// write to stderr all the time, and two that crash at once; "locked" with stdio's lock held by a thread for good. By hand:
// "heap", the system's heap held for good (Windows: no page then, but an end).
int crashing(const char *folder, const std::string &how) {
    if (how != "no-page") {
        port_crash_page_on();
    }
    if (port_log_file_start(folder) == 0) {
        return 3;
    }
    std::fprintf(stderr, "the last words\n");
    std::atomic<int> ready{0};
    if (how == "busy") {
        for (int i = 0; i < 4; i++) {
            std::thread([&ready, i] {
                for (int n = 0;; n++) {
                    std::vector<char> some(size_t(100 + 1000 * (n % 50)));
                    std::fprintf(stderr, "thread %d, %d, %d\n", i, n, int(some[5]));
                    ready += n == 0;
                    std::this_thread::sleep_for(std::chrono::microseconds(50));
                }
            }).detach();
        }
        std::thread([&ready] {
            while (ready < 4) {
            }
            crash();
        }).detach();
    }
    if (how == "locked" || how == "heap") {
        std::thread([&ready, how] {
#ifdef _WIN32
            how == "heap" ? void(HeapLock(GetProcessHeap())) : _lock_file(stderr);
#else
            flockfile(stderr);
#endif
            ready = 4;
            std::this_thread::sleep_for(std::chrono::hours(1));
        }).detach();
    }
    while (how != "page" && how != "no-page" && ready < 4) {
    }
    crash();
    return 4;
}

void run(const char *program, const char *folder, const std::string &how) {
    const bool page = how != "no-page";
    const std::filesystem::path shown = std::filesystem::path(folder) / "page.txt";
    std::filesystem::remove(shown);
    const std::string command = std::string("\"") + program + "\" \"" + folder + "\" " + how;
#ifdef _WIN32
    const int code = std::system(("\"" + command + "\"").c_str()); // (cmd takes the outer quotes away)
#else
    const int code = std::system(command.c_str());
#endif
    std::string words;
    for (int i = 0; page && i < 1000 && (words.empty() || words.back() != '\n'); i++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        words = read(shown);
    }
    const std::string log = read(std::filesystem::path(folder) / PORT_LOG_FILE);
    const int before = failures;
    CHECK(code != 0);
    CHECK(log.find("the last words\n") != std::string::npos);
    CHECK(log.find("crashed: ") != std::string::npos);
    CHECK(std::filesystem::exists(shown) == page);
    CHECK(!page || words.find("exception 0xC0000005 in crash_test.exe+0x") == 0 || words.find("signal 11, ") == 0);
    if (failures != before) {
        std::printf("(%s: code %d, the page's words \"%s\", the log's end:)\n%s\n", how.c_str(), code, words.c_str(),
                    log.substr(log.size() > 2000 ? log.size() - 2000 : 0).c_str());
    }
}

} // namespace

int main(int argc, char **argv) {
    const char *why = port_crash_start(argv);
    if (why != nullptr) { // the page
        std::ofstream(std::filesystem::path(argc == 3 ? argv[1] : ".") / "page.txt") << why << "\n";
        return std::getenv("ER_CRASH_WHY") != nullptr && std::getenv("ER_CRASH_WHY")[0] != 0;
    }
    if (argc == 3) {
        return crashing(argv[1], argv[2]);
    }
    const char *folder = argc > 1 ? argv[1] : "crash_test_files";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    for (const char *how : {"page", "no-page", "busy", "locked"}) {
        run(argv[0], folder, how);
    }
    std::printf(failures == 0 ? "crash: ok\n" : "crash: %d failed\n", failures);
    return failures != 0;
}
