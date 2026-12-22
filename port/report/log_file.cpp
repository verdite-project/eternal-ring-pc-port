// The log's files (port/include/port/log_file.h): stderr is a pipe, and a thread writes what comes out of it to where
// stderr went before and, a line at a time and with the private words gone, to the file.
#include "port/log_file.h"

#include "redact.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#else
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#endif

extern "C" {
#include "port/file_replace.h"
}

namespace {

constexpr int STDERR = 2;
constexpr size_t LONGEST_LINE = 8192;
constexpr size_t MOST_BYTES = 20u << 20; // (a fault that says something at each frame must not fill the disk)
constexpr char END = '\0';               // written to the pipe: no text has one

#ifdef _WIN32
int make_pipe(int ends[2]) { return _pipe(ends, 1 << 16, _O_BINARY | _O_NOINHERIT); }
bool has_room() { return true; } // (crash.c has a limit for all of it)
#else
int make_pipe(int ends[2]) {
    if (pipe(ends) != 0) {
        return -1;
    }
    fcntl(ends[0], F_SETFD, FD_CLOEXEC);
    fcntl(ends[1], F_SETFD, FD_CLOEXEC);
    return 0;
}
// (nobody empties the pipe any more when it was the copying thread that crashed)
bool has_room() {
    pollfd p{STDERR, POLLOUT, 0};
    return poll(&p, 1, 500) == 1;
}
#endif

std::mutex lock; // the file's
std::FILE *file;
size_t written;
std::vector<report::Redaction> words;
std::chrono::steady_clock::time_point began;

int stderr_before = -1;
std::atomic<bool> running{false}, done{false}, last_words{false};

void write_line(const std::string &line, bool with_time) {
    std::lock_guard<std::mutex> hold(lock);
    if (file == nullptr || (written > MOST_BYTES && !last_words)) {
        return;
    }
    char time[32] = "         ";
    if (with_time) {
        const std::chrono::duration<double> since = std::chrono::steady_clock::now() - began;
        std::snprintf(time, sizeof(time), "%8.2f ", since.count());
    }
    const std::string text = time + report::redact(line, words) + "\n";
    std::fwrite(text.data(), 1, text.size(), file);
    written += text.size();
    if (written > MOST_BYTES) {
        std::fputs("(the log is full: no more of this run is kept)\n", file);
    }
    std::fflush(file);
}

void copy(int from, int to) {
    std::string line;
    char bytes[4096];
    for (bool ended = false; !ended;) {
        const auto got = read(from, bytes, sizeof(bytes));
        if (got <= 0) {
            break;
        }
        size_t length = 0;
        while (length < size_t(got) && bytes[length] != END) {
            length++;
        }
        ended = length < size_t(got);
        if (to >= 0 && length > 0 && write(to, bytes, unsigned(length)) < 0) {
            to = -1; // (nobody reads there any more)
        }
        for (size_t i = 0; i < length; i++) {
            if (bytes[i] == '\n' || line.size() >= LONGEST_LINE) {
                write_line(line, true);
                line.clear();
            }
            if (bytes[i] != '\n' && bytes[i] != '\r') {
                line += bytes[i];
            }
        }
    }
    if (!line.empty()) {
        write_line(line, true);
    }
    // (`from` stays open: another thread may be writing to the pipe still, and that must not be a SIGPIPE)
    {
        std::lock_guard<std::mutex> hold(lock);
        std::fclose(file);
        file = nullptr;
    }
    done = true;
}

} // namespace

extern "C" int port_log_file_start(const char *folder) {
    const std::string name = std::string(folder) + "/" PORT_LOG_FILE, before = std::string(folder) + "/" PORT_LOG_FILE_BEFORE;
    int ends[2];
    if (running) {
        return 0;
    }
    port_replace_file(name.c_str(), before.c_str()); // (none yet: the first run)
    file = std::fopen(name.c_str(), "wb");
    if (file == nullptr) {
        return 0;
    }
    words = report::private_words(folder);
    began = std::chrono::steady_clock::now();
    written = 0;
    std::fflush(stderr);
    stderr_before = dup(STDERR); // (-1: a program without a console)
#ifndef _WIN32
    if (stderr_before < 0) {
        stderr_before = open("/dev/null", O_WRONLY); // (what is said after the log's end must not be a SIGPIPE)
    }
#endif
    if (make_pipe(ends) != 0) {
        std::fclose(file);
        file = nullptr;
        return 0;
    }
#ifndef _WIN32
    if (stderr_before >= 0) {
        fcntl(stderr_before, F_SETFD, FD_CLOEXEC);
    }
#endif
    dup2(ends[1], STDERR);
    close(ends[1]);
    done = false;
    running = true;
    std::thread(copy, ends[0], stderr_before).detach();
    std::atexit(port_log_file_end);
    return 1;
}

extern "C" int port_log_file_running(void) { return running; }

extern "C" void port_log_file_add(const char *line) { write_line(line, false); }

extern "C" void port_log_file_last_words(void) { last_words = true; }

extern "C" void port_log_file_end(void) {
    if (!running.exchange(false)) {
        return;
    }
    // (stderr has no buffer to flush, and stdio's lock may be another thread's)
    const char end = END;
    const bool said = has_room() && write(STDERR, &end, 1) == 1;
    if (stderr_before >= 0) {
        dup2(stderr_before, STDERR);
    }
    // (not for ever: the program that ends here may have crashed in the middle of anything)
    for (int i = 0; said && !done && i < 200; i++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}
