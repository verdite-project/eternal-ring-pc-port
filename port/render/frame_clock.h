// Which of the game's frames, and how far between them, a picture seen at a moment shows (docs/render/DESIGN.md,
// "Pictures between game frames"). Numbers only: no thread, no clock and no GPU of its own.
#pragma once

#include "scene.h"

#include <cstddef>
#include <deque>
#include <memory>

namespace render {

// A frame the game has ended, and the newest one until then that has a capture (what the ring menu lies on).
struct Ended {
    std::shared_ptr<const Frame> frame, kept;
    double at = 0;   // when its step was due
    double done = 0; // when it was ended
};

// What a picture is made of. `before` may be null: then it is `now` as it is.
struct Shot {
    std::shared_ptr<const Frame> before, now, kept;
    float t = 1;
    Turn turn;
    double at = 0; // the game's time it shows
};

class FrameClock {
public:
    void add(Ended e);
    void clear() { *this = FrameClock(); }
    // The picture seen at `when`, asked for at `now`. Its `now` is null when there is no frame yet.
    Shot pick(double when, double now);
    // How long after a step was due its frame begins to be seen, less a step
    double room() const { return room_; }

private:
    void follow(double when);

    std::deque<Ended> frames_; // the one that is seen or was seen last, then those that are still to come
    static constexpr size_t MOST = 8, SAMPLES = 128;
    double late_[SAMPLES] = {}, ahead_[SAMPLES] = {}; // how long the last frames took, and how early pictures are asked for
    size_t lates_ = 0, aheads_ = 0;
    double room_ = -1, asked_ = 0, shown_ = 0;
};

} // namespace render
