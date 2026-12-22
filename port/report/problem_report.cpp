// Report a Problem (port/include/port/problem_report.h). On the game's thread: what must be taken at once, then the wait
// for the quick save. On a thread of its own: the files read and zipped, for which play does not stop. After Holyland's
// port/report/problem_report.cpp (github.com/verdite-project/holyland, MIT).
#include "port/problem_report.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <optional>
#include <string>
#include <thread>

#include "pc_facts.hpp"
#include "redact.hpp"
#include "report_bundle.hpp"
#include "report_link.hpp"

extern "C" {
#include "port/copies.h"
#include "port/log_file.h"
#include "port/native.h"
#include "port/notice.h"
#include "port/platform.h"
#include "port/settings.h"
#include "port/shots.h"
#include "port/ui.h"
#include "port/version.h"
#include "port/window.h"
}

namespace fs = std::filesystem;

extern "C" {
void (*port_report_here)(PortQuickInfo *here);
}

namespace {

constexpr const char *REPOSITORY = "verdite-project/eternal-ring-pc-port";
constexpr size_t LINK_BYTES = 8000;       // GitHub refuses a much longer link
constexpr size_t LOG_HEAD_LINES = 300;    // a log's start: the build, the graphics card, the settings
constexpr size_t LOG_TAIL_BYTES = 3u << 20; // and its end: what happened last
constexpr size_t LOG_BEFORE_TAIL_BYTES = 1u << 20;
constexpr size_t CRASH_LINES_BYTES = 2500; // of the log's end in the form
constexpr auto LOG_BEFORE_AGE = std::chrono::hours(24);
constexpr double DONE_SECONDS = 15;
constexpr const char *QUICK_NOW = "quick-now.erquick", *PICTURE = "screenshot.png";

constexpr const char *README =
    "A problem report of the Eternal Ring PC port. The program sent this file to nobody: look through it, and leave out\n"
    "what you do not want to post.\n\n"
    "system.txt        the build, the system, the processor, memory, the graphics card, screens, window, sound, controllers\n"
    "game.txt          the run: where in the game, how long, the renderer; and what the report could not take\n"
    "crash.txt         how the game stopped (after a crash only)\n"
    "settings.json     the settings\n"
    "environment.txt   the command line and the variables that change the game, SDL or the graphics driver\n"
    "logs/             this run's log and the one before it\n"
    "screenshot.png    the game's last picture\n"
    "saves/            the memory cards' saves of this game, the quick saves, and quick-now.erquick taken for the report\n\n"
    "Your home folder, your name, your computer's name and e-mail addresses are taken out of the texts. Nothing in it is\n"
    "from the game's disc but the picture.\n\n"
    "quick-now.erquick loads with --quick-load FILE.\n";

std::string format(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
std::string format(const char *fmt, ...) {
    char text[4096];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    return text;
}

// ---- What is known of this program ----------------------------------------------------------------------------------

std::string build_facts() {
    std::string out = format("Eternal Ring PC port: %s (%s)%s", port_version[0] != 0 ? port_version : "a developer's build",
                             port_build_rev, port_build_optimized ? "" : ", NOT optimized: slow");
#if defined(__clang__)
    out += format("; clang %d.%d\n", __clang_major__, __clang_minor__);
#elif defined(__GNUC__)
    out += format("; gcc %d.%d\n", __GNUC__, __GNUC_MINOR__);
#else
    out += "\n";
#endif
    return out;
}

std::string system_facts(const fs::path &folder) {
    char window[8192] = "";
    port_window_describe(window, sizeof(window));
    return build_facts() + report::os_facts() + report::cpu_facts() + report::memory_facts() + window +
           report::disk_facts(folder);
}

std::string run_facts() {
    const char *gpu = port_native_gpu();
    const std::string disc = port_options.disc != nullptr ? port_options.disc : "?";
    std::string out = format("Running for: %.0f s, %llu vblanks\n", port_wall_seconds(),
                             static_cast<unsigned long long>(port_vblank_count()));
    out += report::process_memory_facts("The game's memory");
    out += "Disc: " + disc.substr(disc.find_last_of("/\\") + 1) + "\n";
    out += format("Renderer: %s%s%s\n", port_native_on ? "native" : port_options.renderer, gpu[0] != 0 ? ", " : "", gpu);
    return out;
}

// The form's "Where in the game"
std::string where_in_game() {
    const char *refused = port_quick_file_refused();
    PortQuickInfo here{};
    if (port_report_here == nullptr || (refused != nullptr && std::string(refused) == PORT_QUICK_ONLY_IN_PLAY)) {
        return "Not in play (the title, a loading screen or a movie)";
    }
    port_report_here(&here);
    return format("Stage %d (%.*s), at %.0f, %.0f, %.0f. Level %d, HP %d/%d, MP %d/%d", int(here.stage), PORT_QUICK_PLACE,
                  here.place, double(here.position[0]), double(here.position[1]), double(here.position[2]),
                  int(here.level), int(here.hp), int(here.hp_max), int(here.mp), int(here.mp_max));
}

// ---- The zip --------------------------------------------------------------------------------------------------------

// What the game's thread took, for the zip's
struct Taken {
    std::string stem;    // the zip's name
    fs::path data, parts; // the data folder; where the picture and the quick save wait
    fs::path settings, cards;
    std::string system, run, where, environment, crash, title;
    std::string notes; // what the report could not take
    bool log = false;
};

struct Made {
    std::optional<fs::path> zip;
    std::string link;
};

void add_logs(report::ReportBundle &bundle, const Taken &t, std::string &notes) {
    if (!t.log) {
        notes += "No log: this run writes none (a second copy of the game, or a developer's run)\n";
        return;
    }
    if (!bundle.add_log("logs/" PORT_LOG_FILE, t.data / PORT_LOG_FILE, LOG_HEAD_LINES, LOG_TAIL_BYTES)) {
        notes += "No log: its file could not be read\n";
    }
    const fs::path before = t.data / PORT_LOG_FILE_BEFORE;
    if (report::written_within(before, LOG_BEFORE_AGE)) {
        bundle.add_log("logs/" PORT_LOG_FILE_BEFORE, before, LOG_HEAD_LINES, LOG_BEFORE_TAIL_BYTES);
    }
}

void add_saves(report::ReportBundle &bundle, const Taken &t) {
    std::error_code error;
    if (fs::exists(t.parts / QUICK_NOW, error)) {
        bundle.add_save(std::string("saves/") + QUICK_NOW, t.parts / QUICK_NOW);
    }
    bundle.add_card("saves/mc0/", t.cards / "mc0");
    bundle.add_card("saves/mc1/", t.cards / "mc1");
    bundle.add_quick_saves("saves/quicksaves/", t.data / "quicksaves");
}

Made make_whole(const Taken &t) {
    std::string notes = t.notes;
    std::error_code error;
    report::ReportBundle bundle(report::private_words(t.data.string().c_str()));
    bundle.add_text("README.txt", README);
    bundle.add_text("system.txt", t.system);
    bundle.add_text("environment.txt", t.environment);
    if (!t.crash.empty()) {
        bundle.add_text("crash.txt", t.crash);
    }
    if (const auto settings = report::read_text(t.settings)) {
        bundle.add_text("settings.json", *settings);
    }
    add_logs(bundle, t, notes);
    if (!t.parts.empty()) {
        bundle.add_file(PICTURE, t.parts / PICTURE);
    }
    add_saves(bundle, t);
    if (!t.where.empty()) {
        bundle.add_text("game.txt", "Where: " + t.where + "\n" + t.run);
    }
    if (!notes.empty()) {
        bundle.add_text("not-here.txt", notes);
    }
    if (!t.parts.empty()) {
        fs::remove_all(t.parts, error);
    }
    Made made;
    made.zip = bundle.write(t.data / "reports", t.stem);
    const std::string details =
        "Report file: " + t.stem + ".zip\n\n" + t.system + (t.run.empty() ? "" : "\n" + t.run) +
        (t.crash.empty() ? "" : "\n" + t.crash);
    made.link = report::issue_url({REPOSITORY, bundle.redacted(t.title), "", bundle.redacted(t.where),
                                   bundle.redacted(details)},
                                  LINK_BYTES);
    return made;
}

// A report that fails must not end the game: a folder that goes away while it is read, no memory
Made make(const Taken &t) {
    try {
        return make_whole(t);
    } catch (const std::exception &e) {
        std::error_code error;
        port_log("report: %s", e.what());
        if (!t.parts.empty()) {
            fs::remove_all(t.parts, error);
        }
        return {};
    }
}

// The form and the zip's folder opened; what the player is told
std::string open(const Made &made) {
    if (!made.zip) {
        return "The report could not be made: is the disk full?";
    }
    const std::string name = made.zip->filename().string();
    const char *no_open = std::getenv("ER_REPORT_NO_OPEN"); // (tests)
    const bool open_it = (no_open == nullptr || no_open[0] == 0) && !port_options.headless;
    if (open_it) {
        port_window_open_link(report::file_link(made.zip->parent_path().generic_string()).c_str());
        if (port_window_open_link(made.link.c_str())) {
            return "Report saved: " + name + ". Drag it into the form in your browser. Its folder is open too.";
        }
    }
    report::keep_link(*made.zip, made.link);
    return "Report saved: " + name + " in the data folder's reports. The browser did not open: the form's link is beside it.";
}

// ---- The menu's -----------------------------------------------------------------------------------------------------

struct Report {
    enum class Step { none, quick_save, zip } step = Step::none;
    Taken taken;
    Made made;
    std::atomic<bool> done{false};
    std::thread thread;
    std::string message;
    ~Report() {
        if (thread.joinable()) { // (the program ends meanwhile)
            thread.join();
        }
    }
};
Report now;

void say(double seconds, const std::string &text) {
    now.message = text;
    port_notice_for(seconds, "%s", text.c_str());
}

Taken take() {
    Taken t;
    std::error_code error;
    t.data = port_data_dir();
    t.stem = "eternal-ring-report-" + report::report_timestamp();
    t.parts = t.data / "reports" / (t.stem + ".parts");
    fs::create_directories(t.parts, error);
    if (!port_shots_newest((t.parts / PICTURE).string().c_str())) {
        t.notes += "No picture: none was drawn yet, or it could not be written\n";
    }
    port_quick_request_save_file((t.parts / QUICK_NOW).string().c_str());
    t.system = system_facts(t.data);
    t.run = run_facts();
    t.environment = report::environment_facts(report::this_command_line());
    t.settings = port_options.settings != nullptr ? fs::path(port_options.settings) : t.data / "settings.json";
    t.cards = port_options.saves != nullptr ? fs::path(port_options.saves) : t.data / "saves";
    t.log = port_log_file_running() != 0;
    return t;
}

// The log's last lines, for the form
std::string log_end(const fs::path &log) {
    const auto text = report::read_text(log);
    return text ? report::head_and_tail(*text, 0, CRASH_LINES_BYTES) : "";
}

} // namespace

extern "C" void port_report_start(void) {
    if (now.step != Report::Step::none) {
        say(PORT_NOTICE_SECONDS, "A report is being made already");
        return;
    }
    say(DONE_SECONDS, "Making a report...");
    now.taken = take();
    now.step = Report::Step::quick_save;
}

extern "C" void port_report_vblank(void) {
    if (now.step == Report::Step::quick_save && !port_quick_file_waits()) {
        if (const char *refused = port_quick_file_refused()) {
            now.taken.notes += std::string("No quick save of this moment: ") + refused + "\n";
        }
        now.taken.where = where_in_game();
        now.done = false;
        now.step = Report::Step::zip;
        now.thread = std::thread([] {
            now.made = make(now.taken);
            now.done = true;
        });
        port_ui_hold_at("report"); // (nobody shall die while the form is filled in)
    } else if (now.step == Report::Step::zip && now.done) {
        now.thread.join();
        now.step = Report::Step::none;
        say(DONE_SECONDS, open(now.made));
    }
}

extern "C" const char *port_report_message(void) { return now.message.empty() ? nullptr : now.message.c_str(); }

extern "C" int port_report_crash(const char *why, const char *folder, char *message, size_t size) {
    Taken t;
    t.data = folder;
    t.stem = "eternal-ring-crash-" + report::report_timestamp();
    t.title = std::string("The game stopped: ") + why;
    t.system = system_facts(t.data);
    t.crash = std::string("The game stopped: ") + why + "\n\nThe log's end:\n" + log_end(t.data / PORT_LOG_FILE);
    t.environment = report::environment_facts(report::this_command_line());
    t.settings = port_options.settings != nullptr ? fs::path(port_options.settings) : t.data / "settings.json";
    t.cards = port_options.saves != nullptr ? fs::path(port_options.saves) : t.data / "saves";
    t.log = true;
    const Made made = make(t);
    std::snprintf(message, size, "%s", open(made).c_str());
    return made.zip.has_value();
}
