#include "layers.h"

#include "scene.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

namespace render {

namespace {

// In the game's units, of which a person is about 170 high. The disc's surfaces that are meant to be in one plane are
// up to 0.05 apart; what is meant to lie on another starts at 0.1.
constexpr float APART = 0.05f;
constexpr float OVERLAP = 0.05f;                      // less than this is two edges that meet
constexpr int64_t WORK_A_FRAME = 50000;               // boxes and triangles compared: about half a millisecond
constexpr uint64_t FORGET_AFTER = 600, TIDY_EVERY = 256;

float dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// False for one without a surface.
bool finish(Triangle &t) {
    float e[2][3];
    for (int k = 0; k < 3; k++) {
        e[0][k] = t.corner[1][k] - t.corner[0][k];
        e[1][k] = t.corner[2][k] - t.corner[0][k];
        t.low[k] = std::min({t.corner[0][k], t.corner[1][k], t.corner[2][k]});
        t.high[k] = std::max({t.corner[0][k], t.corner[1][k], t.corner[2][k]});
    }
    for (int k = 0; k < 3; k++)
        t.normal[k] = e[0][(k + 1) % 3] * e[1][(k + 2) % 3] - e[0][(k + 2) % 3] * e[1][(k + 1) % 3];
    float long_ = std::sqrt(dot(t.normal, t.normal));
    if (!(long_ > 1e-4f))
        return false;
    for (float &n : t.normal)
        n /= long_;
    return true;
}

bool boxes_touch(const float *low, const float *high, const float *low2, const float *high2) {
    for (int k = 0; k < 3; k++)
        if (low[k] > high2[k] + APART || low2[k] > high[k] + APART)
            return false;
    return true;
}

bool on_plane(const Triangle &plane, const Triangle &t) {
    for (const float *c : t.corner) {
        float from[3] = {c[0] - plane.corner[0][0], c[1] - plane.corner[0][1], c[2] - plane.corner[0][2]};
        if (std::fabs(dot(from, plane.normal)) > APART)
            return false;
    }
    return true;
}

constexpr uint32_t A_FEW = 4;

void halve(Tree &tree, uint32_t node) {
    float low[3] = {1e30f, 1e30f, 1e30f}, high[3] = {-1e30f, -1e30f, -1e30f};
    const uint32_t first = tree.nodes[node].first, count = tree.nodes[node].count;
    for (uint32_t i = first; i < first + count; i++)
        for (int k = 0; k < 3; k++) {
            low[k] = std::min(low[k], tree.triangles[i].low[k]);
            high[k] = std::max(high[k], tree.triangles[i].high[k]);
        }
    memcpy(tree.nodes[node].low, low, sizeof low);
    memcpy(tree.nodes[node].high, high, sizeof high);
    if (count <= A_FEW)
        return;
    int axis = 0;
    for (int k = 1; k < 3; k++)
        if (high[k] - low[k] > high[axis] - low[axis])
            axis = k;
    auto from = tree.triangles.begin() + first;
    std::nth_element(from, from + count / 2, from + count, [axis](const Triangle &a, const Triangle &b) {
        float x = a.low[axis] + a.high[axis], y = b.low[axis] + b.high[axis];
        return x != y ? x < y : a.number < b.number;
    });
    const uint32_t next = uint32_t(tree.nodes.size());
    tree.nodes[node].next = next;
    tree.nodes.push_back({{}, {}, first, count / 2, 0});
    tree.nodes.push_back({{}, {}, first + count / 2, count - count / 2, 0});
    halve(tree, next);
    halve(tree, next + 1);
}

// `met(a, b)` for the triangles of the two nodes whose boxes touch, until it says true; of one tree each pair once.
template <typename Met>
bool meet(const Tree &a, uint32_t x, const Tree &b, uint32_t y, int64_t &work, Met &&met) {
    const Tree::Node &n = a.nodes[x], &m = b.nodes[y];
    const bool same = &a == &b && x == y;
    work--;
    if (!boxes_touch(n.low, n.high, m.low, m.high))
        return false;
    if (!n.next && !m.next) {
        work -= n.count * m.count;
        for (uint32_t i = 0; i < n.count; i++)
            for (uint32_t j = same ? i + 1 : 0; j < m.count; j++)
                if (met(a.triangles[n.first + i], b.triangles[m.first + j]))
                    return true;
        return false;
    }
    if (same)
        return meet(a, n.next, b, n.next, work, met) || meet(a, n.next, b, n.next + 1, work, met) ||
               meet(a, n.next + 1, b, n.next + 1, work, met);
    if (n.next && (!m.next || n.count >= m.count))
        return meet(a, n.next, b, y, work, met) || meet(a, n.next + 1, b, y, work, met);
    return meet(a, x, b, m.next, work, met) || meet(a, x, b, m.next + 1, work, met);
}

} // namespace

Tree::Tree(std::vector<Triangle> &&all) : triangles(std::move(all)) {
    nodes.push_back({{}, {}, 0, uint32_t(triangles.size()), 0});
    halve(*this, 0);
}

bool in_one_plane(const Triangle &a, const Triangle &b) {
    if (!boxes_touch(a.low, a.high, b.low, b.high) || std::fabs(dot(a.normal, b.normal)) < 0.999f)
        return false;
    if (!on_plane(a, b) && !on_plane(b, a))
        return false;
    // Seen along the axis they face most, an edge of either that has all of the other on its far side parts them.
    int up = 0;
    for (int k = 1; k < 3; k++)
        if (std::fabs(a.normal[k]) > std::fabs(a.normal[up]))
            up = k;
    const int x = (up + 1) % 3, y = (up + 2) % 3;
    for (int turn = 0; turn < 2; turn++) {
        const Triangle &p = turn ? b : a, &q = turn ? a : b;
        for (int i = 0; i < 3; i++) {
            const float *from = p.corner[i], *to = p.corner[(i + 1) % 3], *third = p.corner[(i + 2) % 3];
            float across[2] = {to[y] - from[y], from[x] - to[x]};
            float long_ = std::sqrt(across[0] * across[0] + across[1] * across[1]);
            if (long_ < 1e-6f)
                return false;
            auto side = [&](const float *c) {
                return ((c[x] - from[x]) * across[0] + (c[y] - from[y]) * across[1]) / long_;
            };
            float inside = side(third) < 0 ? -1.0f : 1.0f;
            if (std::max({side(q.corner[0]) * inside, side(q.corner[1]) * inside, side(q.corner[2]) * inside}) < OVERLAP)
                return false;
        }
    }
    return true;
}

std::shared_ptr<Solid> make_solid(const RenderVertex *v, uint32_t vertices, const uint32_t *i, uint32_t indices) {
    static std::atomic<uint64_t> numbers{0};
    auto s = std::make_shared<Solid>();
    s->number = ++numbers;
    s->places.reserve(vertices * 3);
    s->bones.reserve(vertices);
    for (uint32_t k = 0; k < vertices; k++) {
        s->places.insert(s->places.end(), v[k].position, v[k].position + 3);
        s->bones.push_back(v[k].bone);
    }
    s->indices.assign(i, i + indices);
    return s;
}

std::vector<uint8_t> layers_within(const Solid &s) {
    const uint32_t count = uint32_t(s.indices.size() / 3);
    std::vector<uint8_t> layer(count, 0);
    std::vector<Triangle> all;
    all.reserve(count);
    for (uint32_t t = 0; t < count; t++) {
        const uint32_t *i = &s.indices[t * 3];
        Triangle a;
        if (s.bones[i[0]] != s.bones[i[1]] || s.bones[i[0]] != s.bones[i[2]])
            continue;
        for (int c = 0; c < 3; c++)
            memcpy(a.corner[c], &s.places[i[c] * 3], sizeof a.corner[c]);
        a.number = t;
        if (finish(a))
            all.push_back(a);
    }
    std::vector<std::pair<uint32_t, uint32_t>> over; // the later, the earlier
    const Tree tree(std::move(all));
    int64_t work = 0;
    meet(tree, 0, tree, 0, work, [&](const Triangle &a, const Triangle &b) {
        if (s.bones[s.indices[a.number * 3]] == s.bones[s.indices[b.number * 3]] && in_one_plane(a, b))
            over.emplace_back(std::max(a.number, b.number), std::min(a.number, b.number));
        return false;
    });
    std::sort(over.begin(), over.end());
    for (auto &o : over)
        layer[o.first] = std::max<uint8_t>(layer[o.first], std::min<uint8_t>(MOST_LAYERS, layer[o.second] + 1));
    return layer;
}

const Layers::Placed &Layers::place(const Hash128 &key, const Frame &frame, uint32_t instance) {
    auto found = placed_.find(key);
    if (found != placed_.end()) {
        found->second.used = frame_;
        return found->second;
    }
    const SceneInstance &in = frame.instances[instance];
    const Solid &s = *in.solid;
    std::vector<Triangle> all;
    all.reserve(s.indices.size() / 3);
    for (uint32_t t = 0; t < s.indices.size() / 3; t++) {
        Triangle a;
        bool hidden = false;
        for (int c = 0; c < 3; c++) {
            uint32_t v = s.indices[t * 3 + c];
            const Matrix &m = frame.bones[in.first_bone + s.bones[v]];
            const float *at = &s.places[v * 3];
            hidden |= m.m[3][3] == 0;
            for (int k = 0; k < 3; k++)
                a.corner[c][k] = m.m[0][k] * at[0] + m.m[1][k] * at[1] + m.m[2][k] * at[2] + m.m[3][k];
        }
        a.number = t;
        if (!hidden && finish(a))
            all.push_back(a);
    }
    work_ -= int64_t(s.indices.size()) * 4;
    return placed_.emplace(key, Placed{Tree(std::move(all)), frame_}).first->second;
}

void Layers::give(Frame &frame) {
    const uint32_t count = uint32_t(frame.instances.size());
    std::vector<Hash128> keys(count);
    frame_++;
    work_ = WORK_A_FRAME;
    for (uint32_t i = 0; i < count; i++) {
        const SceneInstance &s = frame.instances[i];
        // (one with a bias of its own has been given its place by the game)
        if (!s.solid || s.in.state.depth != RENDER_DEPTH_GREATER || s.in.z_bias != 0 || s.in.z_offset_bias != 0)
            continue;
        uint64_t what[3] = {s.solid->number, s.in.camera, s.in.state.depth_write};
        keys[i] = hash_bytes(&frame.bones[s.first_bone], s.in.bone_count * sizeof(Matrix),
                             hash_bytes(what, sizeof what));
    }
    if (settled_ && keys == last_) {
        for (uint32_t i = 0; i < count; i++)
            frame.instances[i].layer = given_[i];
        return;
    }
    settled_ = true;
    given_.assign(count, 0);
    std::vector<uint32_t> still;
    for (uint32_t i = 0; i < count; i++) {
        if (keys[i] == Hash128{})
            continue;
        uint64_t &seen = seen_[keys[i]];
        bool stands = seen && seen + 1 >= frame_; // (drawn there in the frame before too)
        seen = frame_;
        if (!stands) {
            settled_ = false;
            continue;
        }
        if (work_ <= 0 && !placed_.count(keys[i])) {
            settled_ = false;
            continue;
        }
        const Placed &mine = place(keys[i], frame, i);
        for (uint32_t j : still) {
            const Placed &other = place(keys[j], frame, j);
            const SceneInstance &under = frame.instances[j];
            const Tree::Node &a = mine.tree.nodes[0], &b = other.tree.nodes[0];
            if (!under.in.state.depth_write || under.in.camera != frame.instances[i].in.camera ||
                keys[j] == keys[i] || !boxes_touch(a.low, a.high, b.low, b.high))
                continue;
            Hash128 both = hash_bytes(&keys[j], sizeof keys[j], keys[i]);
            auto found = pairs_.find(both);
            if (found == pairs_.end()) {
                if (work_ <= 0) {
                    settled_ = false;
                    continue;
                }
                bool touch = meet(mine.tree, 0, other.tree, 0, work_, in_one_plane);
                compared++;
                found = pairs_.emplace(both, Pair{touch, frame_}).first;
            }
            found->second.used = frame_;
            if (found->second.touch)
                given_[i] = std::max<uint8_t>(
                    given_[i], std::min<int>(MOST_LAYERS, given_[j] + under.solid->deepest + 1));
        }
        still.push_back(i);
    }
    for (uint32_t i = 0; i < count; i++)
        frame.instances[i].layer = given_[i];
    last_ = std::move(keys);
    if (frame_ % TIDY_EVERY == 0) {
        auto old = [&](uint64_t used) { return used + FORGET_AFTER < frame_; };
        for (auto i = seen_.begin(); i != seen_.end();)
            i = old(i->second) ? seen_.erase(i) : std::next(i);
        for (auto i = placed_.begin(); i != placed_.end();)
            i = old(i->second.used) ? placed_.erase(i) : std::next(i);
        for (auto i = pairs_.begin(); i != pairs_.end();)
            i = old(i->second.used) ? pairs_.erase(i) : std::next(i);
    }
}

} // namespace render
