// A crash (port/platform/crash.c): this program starts itself, that run crashes, and what the crash starts is this program
// again with the same arguments and the words for the page. Nothing is shown. Argument: a folder for the files.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

#include "port/crash.h"
#include "port/log_file.h"
extern "C" {
#include "port/host.h"
#include "port/platform.h"
}

// fiber.c's: for the game's packets, and for no memory
extern "C" void ee_address_add_window(const void *, size_t) {}
extern "C" void port_fatal(const char *file, int line, const char *format, ...) {
    std::fprintf(stderr, "%s:%d: %s\n", file, line, format);
    std::exit(5);
}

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

[[noreturn]] void throw_it() { throw std::runtime_error("nobody takes this"); }

// On a fiber, as all of the game's threads are, whose exceptions Windows cannot say are nobody's
std::string on_fiber;
PortFiber *fiber;

void in_a_fiber(void *) {
    if (on_fiber == "throw-fiber") {
        throw_it();
    }
    if (on_fiber == "catch-fiber") {
        try {
            throw_it();
        } catch (const std::exception &e) {
            std::fprintf(stderr, "taken: %s\n", e.what());
        }
        port_fiber_switch(fiber, port_fiber_main());
    }
#ifdef _WIN32
    if (on_fiber == "probe") { // another's code that looks whether there is memory, and handles that there is none
        std::fprintf(stderr, "no memory there: %d\n", int(IsBadReadPtr(reinterpret_cast<void *>(64), 1)));
        port_fiber_switch(fiber, port_fiber_main());
    }
    if (on_fiber == "driver") { // another's code that crashes
        using Fill = void(WINAPI *)(void *, size_t, unsigned char);
        reinterpret_cast<Fill>(reinterpret_cast<void *>(GetProcAddress(GetModuleHandleA("ntdll.dll"), "RtlFillMemory")))(
            nowhere, 64, 1);
    }
#endif
    crash();
}

// The run that crashes. How: "no-page" as in a test's run, "page" as in a player's; "busy" with threads that allocate and
// write to stderr all the time, and two that crash at once; "locked" with stdio's lock held by a thread for good.
// "fiber": it is one of the game's threads that crashes, "driver": in another's code, called from there; "probe": it does
// not crash. "throw...": a C++ exception that nobody takes, on this thread, another, a fiber, or out of a noexcept
// function; "catch-fiber": one that is taken. By hand:
// "heap", the system's heap held for good (Windows: no page then, but an end).
int crashing(const char *folder, const std::string &how) {
    if (how != "no-page" && how != "throw-no-page") {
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
    if (how == "throw" || how == "throw-no-page") {
        throw_it();
    }
    if (how == "throw-thread") {
        std::thread(throw_it).join();
    }
    if (how == "throw-noexcept") {
        []() noexcept { throw_it(); }();
    }
    if (how == "abort") {
        std::abort();
    }
    if (how == "fiber" || how == "driver" || how == "probe" || how == "throw-fiber" || how == "catch-fiber") {
        on_fiber = how;
        fiber = port_fiber_create(0x40000, in_a_fiber, nullptr);
        port_fiber_switch(port_fiber_main(), fiber);
        std::fprintf(stderr, "it went on\n");
        return 0;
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

int start(const char *program, const char *folder, const std::string &how) {
    const std::string command = std::string("\"") + program + "\" \"" + folder + "\" " + how;
#ifdef _WIN32
    return std::system(("\"" + command + "\"").c_str()); // (cmd takes the outer quotes away)
#else
    return std::system(command.c_str());
#endif
}

// A run that goes on, since what happened was handled
void run_on(const char *program, const char *folder, const std::string &how, const char *said) {
    CHECK(start(program, folder, how) == 0);
    const std::string log = read(std::filesystem::path(folder) / PORT_LOG_FILE);
    CHECK(log.find(said) != std::string::npos && log.find("it went on\n") != std::string::npos);
    CHECK(log.find("crashed: ") == std::string::npos);
}

// why: how the page's words begin; nullptr: with the fault that crash() is
void run(const char *program, const char *folder, const std::string &how, const std::string &where = "crash_test.exe+0x",
         const char *why = nullptr) {
    const bool page = how != "no-page" && how != "throw-no-page";
    const std::filesystem::path shown = std::filesystem::path(folder) / "page.txt";
    std::filesystem::remove(shown);
    const int code = start(program, folder, how);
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
    CHECK(why == nullptr || log.find(std::string("crashed: ") + why) != std::string::npos);
    CHECK(!page || (why != nullptr && words.find(why) == 0) || words.find("exception 0xC0000005 in " + where) == 0 || words.find("signal 11, ") == 0);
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
    for (const char *how : {"page", "no-page", "busy", "locked", "fiber"}) {
        run(argv[0], folder, how);
    }
    for (const char *how : {"throw", "throw-no-page", "throw-thread", "throw-fiber", "throw-noexcept"}) {
        run(argv[0], folder, how, "", "uncaught exception std::runtime_error: nobody takes this");
    }
    run_on(argv[0], folder, "catch-fiber", "taken: nobody takes this\n");
#ifdef _WIN32
    run(argv[0], folder, "abort", "", "the program gave up");
    run(argv[0], folder, "driver", "ntdll.dll+0x");
    run_on(argv[0], folder, "probe", "no memory there: 1\n");
#else
    run(argv[0], folder, "abort", "", "signal 6");
#endif
    std::printf(failures == 0 ? "crash: ok\n" : "crash: %d failed\n", failures);
    return failures != 0;
}
