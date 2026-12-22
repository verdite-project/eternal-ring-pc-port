// The game's frames against the host's clock (frame_clock.h)
#include "frame_clock.h"

#include <algorithm>

namespace render {

namespace {

constexpr double GUARD = 0.0005;      // seconds
constexpr double LONGER = 0.02;       // of the time that passes: how fast the pictures may fall behind the game...
constexpr double SHORTER = 0.002;     // ...and come nearer again. Neither can be seen.
constexpr double MOST_STEPS_WAITED = 1; // later than that is a hitch, not a machine's usual pace
constexpr double GAP_STEPS = 3.5;     // the game stood still for longer: it goes on from where it was, without a slow slide

double step_of(const Frame &f) { return f.info.step_seconds > 0 ? double(f.info.step_seconds) : 1001.0 / 60000; }

// The one that only a fiftieth are above
double high(const double *all, size_t n) {
    double sorted[128];
    n = std::min(n, size_t(128));
    std::copy(all, all + n, sorted);
    size_t k = n - 1 - n / 50;
    std::nth_element(sorted, sorted + k, sorted + n);
    return sorted[k];
}

} // namespace

void FrameClock::add(Ended e) {
    if (!frames_.empty() && e.at <= frames_.back().at) // (the clock was set back: a loaded state)
        frames_.clear();
    late_[lates_++ % SAMPLES] = std::clamp(e.done - e.at, 0.0, MOST_STEPS_WAITED * step_of(*e.frame));
    frames_.push_back(std::move(e));
    if (frames_.size() > MOST)
        frames_.pop_front();
}

void FrameClock::follow(double when) {
    double want = high(late_, std::min(lates_, SAMPLES)) + high(ahead_, std::min(aheads_, SAMPLES)) + GUARD;
    double passed = std::clamp(when - asked_, 0.0, 0.1);
    if (room_ < 0 || lates_ < 8)
        room_ = std::max(room_, want);
    else
        room_ = want > room_ ? std::min(want, room_ + passed * LONGER) : std::max(want, room_ - passed * SHORTER);
    asked_ = when;
}

Shot FrameClock::pick(double when, double now) {
    Shot s;
    if (frames_.empty())
        return s;
    const double step = step_of(*frames_.back().frame);
    ahead_[aheads_++ % SAMPLES] = std::clamp(when - now, 0.0, step);
    follow(when);
    double at = std::max(when - step - room_, shown_);
    if (at > when) // (the clock was set back)
        at = when - step - room_;
    shown_ = at;
    while (frames_.size() > 1 && frames_[1].at <= at)
        frames_.pop_front();
    const Ended &first = frames_[0];
    if (frames_.size() > 1 && at > first.at) {
        const Ended &next = frames_[1];
        double from = first.at;
        if (next.at - from > GAP_STEPS * step)
            from = next.at - step;
        if (at > from) {
            s.before = first.frame;
            s.now = next.frame;
            s.kept = next.kept;
            s.t = float((at - from) / (next.at - from));
            s.at = at;
            return s;
        }
    }
    s.now = first.frame;
    s.kept = first.kept;
    s.at = first.at;
    return s;
}

} // namespace render
