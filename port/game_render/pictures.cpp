// The pictures' thread (port/include/port/pictures.h)
#include "port/pictures.h"

#include "port/mouse_hand.h"
#include "port/play_priority.h"
#include "port/refresh_clock.h"
#include "port/screen_vblank.h"
#include "port/thread_name.h"
#include "render.h"
extern "C" {
#include "port/controls.h"
#include "port/fps.h"
#include "port/platform.h"
#include "port/settings.h"
}

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

struct Screen {
    int width = 0, height = 0;
    double hz = 60;
    bool operator==(const Screen &o) const { return width == o.width && height == o.height && hz == o.hz; }
};

std::thread thread;
std::mutex lock; // what follows
std::condition_variable woken;
bool stopping, news;
Screen screen_now;
std::vector<std::string> lines;
thread_local bool of_pictures;

std::atomic<bool> running{false}, lost{false};
// The settings, as the game's thread last read them
std::atomic<int> rate_wanted{PORT_FRAME_RATE_SCREEN}, vsync_wanted{1}, adaptive_wanted{0}, hand_wanted{0};

// The last times something took, and the one that only a few are above
template <int N> class Usual {
public:
    void add(double value) {
        all_[count_++ % N] = value;
        double sorted[N];
        const int n = std::min(count_, N);
        std::copy(all_, all_ + n, sorted);
        const int k = n - 1 - n / 50;
        std::nth_element(sorted, sorted + k, sorted + n);
        high_ = sorted[k];
    }
    double high(double before_any) const { return count_ ? high_ : before_any; }

private:
    double all_[N] = {}, high_ = 0;
    int count_ = 0;
};

// How long before a picture is seen its hand is taken. A picture could always have the newest reading, but that is now a
// little older, now a little newer, and an even turn would shake: so a steady time, by which nearly every picture has a
// reading (Holyland's TurnLead).
class HandDelay {
public:
    double of(double newest_reading_age) {
        if (newest_reading_age <= MOST) { // (older: the mouse is let go, or lies in a menu)
            ages_.add(std::max(newest_reading_age, 0.0));
            delay_ += std::clamp(ages_.high(delay_) - delay_, -A_PICTURE, A_PICTURE);
        }
        return delay_;
    }

private:
    static constexpr double MOST = 0.05, A_PICTURE = 0.00002; // seconds
    Usual<128> ages_;
    double delay_ = 0.01;
};

class Pictures {
public:
    Pictures(bool on_window, double headless_rate) : on_window_(on_window), headless_rate_(headless_rate) {
        const char *path = getenv("ER_PICTURES_LOG"); // (developers: what each picture showed, and when)
        if (path && (log_ = std::fopen(path, "w")))
            std::fputs("when,begun,ended,shown,frame,t,at,eye_x,eye_y,eye_z,ahead_x,ahead_y,ahead_z,turn_right,turn_up,"
                       "cpu_ms,locked,gpu_ms\n",
                       log_);
        const char *lose = getenv("ER_LOSE_PICTURE"); // (developers: as if the graphics device went at that picture)
        lose_at_ = lose ? atoi(lose) : 0;
        const char *on = getenv("ER_LOSE_ON"); // (with it: only on the graphics card of that name)
        if (on && !std::strstr(render_gpu_name(), on))
            lose_at_ = 0;
    }
    ~Pictures() {
        if (log_)
            std::fclose(log_);
    }

    void run() {
        of_pictures = true;
        port_name_thread("er-pictures");
        if (on_window_)
            port_play_thread();
        while (!stopped()) {
            const int wanted = rate_wanted;
            if (on_window_ && wanted == PORT_FRAME_RATE_GAME) {
                if (wait_for_news() && !show(0))
                    return;
                last_ = 0;
                continue;
            }
            follow_screen();
            const double now = port_wall_seconds();
            const double when = next(now, wanted);
            if (when - lead_ > now)
                port_sleep(when - lead_ - now);
            if (stopped() || !show(when))
                return;
        }
    }

private:
    bool stopped() {
        std::lock_guard<std::mutex> hold(lock);
        return stopping;
    }
    bool wait_for_news() {
        std::unique_lock<std::mutex> hold(lock);
        woken.wait_for(hold, std::chrono::milliseconds(100), [] { return news || stopping; });
        const bool had = news;
        news = false;
        return had && !stopping;
    }

    // The screen's refreshes, for the clock that says when the next ones are
    void follow_screen() {
        if (!on_window_)
            return;
        Screen now;
        {
            std::lock_guard<std::mutex> hold(lock);
            now = screen_now;
        }
        const int adaptive = adaptive_wanted;
        if (!(now == screen_) || adaptive != adaptive_) {
            screen_ = now;
            adaptive_ = adaptive;
            refresh_clock_init(&clock_, now.hz);
            seen_ = 0;
            if (now.width > 0)
                (void)port_screen_vblank_open(now.width, now.height, int(std::lround(now.hz)));
        }
        if (adaptive)
            return;
        double at;
        if (port_screen_vblank_last(&at) && at > seen_ + 0.25 / screen_.hz) {
            refresh_clock_add(&clock_, at);
            seen_ = at;
        }
    }

    // When the next picture is to be seen
    double next(double now, int wanted) {
        double hz = on_window_ ? screen_.hz : headless_rate_;
        // With adaptive sync the screen's refreshes come with the pictures: there are none to keep step with, and at its full
        // rate the pictures would have to wait for them after all.
        const bool adaptive = on_window_ && adaptive_wanted;
        if (adaptive) {
            hz = adaptive_sync_most(screen_.hz);
            if (wanted != PORT_FRAME_RATE_SCREEN)
                hz = std::min(hz, double(wanted));
            wanted = PORT_FRAME_RATE_SCREEN;
        }
        const bool vsync = on_window_ && vsync_wanted && !adaptive;
        bool by_screen = on_window_ && !adaptive;
        int every = 1; // (refreshes a picture is on the screen for)
        if (on_window_ && wanted != PORT_FRAME_RATE_SCREEN && !(vsync && wanted >= hz * 0.99)) {
            every = vsync ? refresh_clock_every(hz, wanted) : 0;
            by_screen = every > 0;
            hz = wanted;
        }
        locked_ = by_screen && vsync && refresh_clock_locked(&clock_);
        refresh_ = locked_ ? refresh_clock_period_s(&clock_) : on_window_ ? std::min(1 / hz, 1 / screen_.hz) : 1 / hz;
        period_ = locked_ ? refresh_ * every : 1 / hz;
        // Begun so long before it is seen that it is done in time: what one takes here, and something for the GPU. No
        // sooner than about a refresh before, or the screen would show it a refresh early.
        lead_ = std::clamp(took_.high(0) * 1.2 + 0.001, refresh_ * 0.6, std::max(period_, 0.002));
        double when;
        if (locked_) {
            when = refresh_clock_next_of_s(&clock_, now + lead_, every);
            if (when < last_ + period_ / 2)
                when = refresh_clock_next_of_s(&clock_, last_ + period_ / 2, every);
        } else {
            when = last_ + period_;
            if (when < now + lead_) // (late, or the first: the pictures that cannot be in time are left out)
                when += std::ceil((now + lead_ - when) / period_) * period_;
        }
        last_ = when;
        return when;
    }

    bool show(double when) {
        RenderShow what{};
        const double begun = port_wall_seconds();
        what.when = when;
        if (hand_wanted) {
            const double seen = when > 0 ? when : begun;
            what.has_hand = port_hand_at(seen - hand_delay_.of(seen - port_hand_newest()), what.hand) != 0;
        }
        RenderShown shown = render_show(&what);
        if (lose_at_ && ++count_ >= lose_at_)
            shown = RENDER_LOST;
        const double ended = port_wall_seconds();
        if (log_)
            note(what, begun, ended, shown);
        if (shown == RENDER_LOST) {
            lost = true;
            return false;
        }
        if (shown == RENDER_NOTHING_SHOWN) { // (hidden: no need to ask again at once)
            port_sleep(0.02);
            return true;
        }
        if (shown == RENDER_SHOWN)
            port_fps_picture();
        took_.add(ended - begun);
        // A picture that came too late for its refresh is seen at the next, and where pictures queue up all after it would
        // be a refresh late as well: one is left out. (With refreshes to spare before the next, it catches up by itself.)
        if (locked_ && when > 0 && ended > when + (period_ - refresh_) && render_window_queues())
            last_ += period_;
        return true;
    }

    void note(const RenderShow &what, double begun, double ended, RenderShown shown) {
        RenderShowing s;
        render_showing(&s);
        std::fprintf(log_, "%.6f,%.6f,%.6f,%d,%llu,%.5f,%.6f,%.4f,%.4f,%.4f,%.7f,%.7f,%.7f,%.6f,%.6f,%.3f,%d,%.3f\n", what.when,
                     begun, ended, shown == RENDER_SHOWN, static_cast<unsigned long long>(s.frame), double(s.t), s.at,
                     double(s.eye[0]), double(s.eye[1]), double(s.eye[2]), double(s.ahead[0]), double(s.ahead[1]),
                     double(s.ahead[2]), double(s.turn[0]), double(s.turn[1]), s.cpu_seconds * 1000, int(locked_),
                     s.gpu_seconds * 1000);
    }

    const bool on_window_;
    const double headless_rate_;
    Screen screen_{-1, -1, 60};
    RefreshClock clock_{};
    double seen_ = 0, last_ = 0, period_ = 1.0 / 60, refresh_ = 1.0 / 60, lead_ = 0.005;
    bool locked_ = false;
    int adaptive_ = 0;
    Usual<128> took_;
    HandDelay hand_delay_;
    std::FILE *log_ = nullptr;
    int lose_at_ = 0, count_ = 0;
};

void read_settings() {
    rate_wanted = port_setting(SETTING_FRAME_RATE);
    vsync_wanted = port_setting(SETTING_VSYNC);
    adaptive_wanted = port_setting(SETTING_ADAPTIVE_SYNC);
    hand_wanted = port_controls()->mouse_look && port_controls()->mouse_lead;
}

} // namespace

void port_pictures_start(int on_window, double headless_rate) {
    if (running)
        return;
    read_settings();
    stopping = news = false;
    lost = false;
    thread = std::thread([=] { Pictures(on_window != 0, headless_rate).run(); });
    running = true;
}

void port_pictures_stop(void) {
    if (!running)
        return;
    {
        std::lock_guard<std::mutex> hold(lock);
        stopping = true;
    }
    woken.notify_all();
    thread.join();
    running = false;
}

void port_pictures_log(const char *line) {
    if (!of_pictures) {
        port_log("%s", line);
        return;
    }
    std::lock_guard<std::mutex> hold(lock);
    lines.push_back(line);
}
void port_pictures_say(void) {
    std::vector<std::string> said;
    {
        std::lock_guard<std::mutex> hold(lock);
        said.swap(lines);
    }
    for (const std::string &line : said)
        port_log("%s", line.c_str());
}

int port_pictures_running(void) { return running; }
int port_pictures_lost(void) { return lost; }

void port_pictures_screen(int width, int height, double refresh_hz) {
    std::lock_guard<std::mutex> hold(lock);
    screen_now = {width, height, refresh_hz};
}

void port_pictures_wake(void) {
    read_settings();
    {
        std::lock_guard<std::mutex> hold(lock);
        news = true;
    }
    woken.notify_all();
}
