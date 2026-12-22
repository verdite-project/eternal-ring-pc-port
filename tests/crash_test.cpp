// A crash (port/platform/crash.c): this program starts itself, that run crashes, and what the crash starts is this program
// again with the same arguments and the words for the page. Nothing is shown. Argument: a folder for the files.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>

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

[[gnu::noinline]] void crash() {
    volatile int *nowhere = nullptr;
    *nowhere = 1;
}

// The run that crashes, with the page or (a test's run) without
int crashing(const char *folder, bool page) {
    if (page) {
        port_crash_page_on();
    }
    if (port_log_file_start(folder) == 0) {
        return 3;
    }
    std::fprintf(stderr, "the last words\n");
    crash();
    return 4;
}

void run(const char *program, const char *folder, bool page) {
    const std::filesystem::path shown = std::filesystem::path(folder) / "page.txt";
    std::filesystem::remove(shown);
    const std::string command = std::string("\"") + program + "\" \"" + folder + "\" " + (page ? "page" : "no-page");
#ifdef _WIN32
    CHECK(std::system(("\"" + command + "\"").c_str()) != 0); // (cmd takes the outer quotes away)
#else
    CHECK(std::system(command.c_str()) != 0);
#endif
    for (int i = 0; page && i < 1000 && !std::filesystem::exists(shown); i++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    const std::string log = read(std::filesystem::path(folder) / PORT_LOG_FILE);
    CHECK(log.find("the last words\n") != std::string::npos && log.find("crashed: ") != std::string::npos);
    CHECK(std::filesystem::exists(shown) == page);
    if (page) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100)); // (it may be half written)
        const std::string words = read(shown);
        CHECK(words.find("exception 0xC0000005 in crash_test.exe+0x") == 0 || words.find("signal 11, ") == 0);
    }
}

} // namespace

int main(int argc, char **argv) {
    const char *why = port_crash_start(argv);
    if (why != nullptr) { // the page
        std::ofstream(std::filesystem::path(argc == 3 ? argv[1] : ".") / "page.txt") << why;
        return std::getenv("ER_CRASH_WHY") != nullptr && std::getenv("ER_CRASH_WHY")[0] != 0;
    }
    if (argc == 3) {
        return crashing(argv[1], std::string(argv[2]) == "page");
    }
    const char *folder = argc > 1 ? argv[1] : "crash_test_files";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    run(argv[0], folder, true);
    run(argv[0], folder, false);
    std::printf(failures == 0 ? "crash: ok\n" : "crash: %d failed\n", failures);
    return failures != 0;
}
