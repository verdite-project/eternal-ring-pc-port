// Pictures between two steps of the game: each thing found in the frame before by who it is, and put part of the way.
#include "scene.h"

#include <cmath>
#include <cstring>

namespace render {

namespace {

// Faster than this is a jump, not a movement (the game's units; a stage is some tens of thousands across).
constexpr float MAX_SPEED = 60000.0f; // a second: 1,000 in a step of 1/60
constexpr float MAX_TURN = 0.8f;      // radians in a step (Holyland's INTERP_MAX_TURN)

float lerp(float a, float b, float t) { return a + (b - a) * t; }

struct Quat {
    float x, y, z, w;
};

Quat quat_of(const float m[4][4]) {
    // m[column][row]
    float t = m[0][0] + m[1][1] + m[2][2];
    Quat q;
    if (t > 0) {
        float s = std::sqrt(t + 1) * 2;
        q = {(m[1][2] - m[2][1]) / s, (m[2][0] - m[0][2]) / s, (m[0][1] - m[1][0]) / s, s / 4};
    } else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) {
        float s = std::sqrt(1 + m[0][0] - m[1][1] - m[2][2]) * 2;
        q = {s / 4, (m[0][1] + m[1][0]) / s, (m[2][0] + m[0][2]) / s, (m[1][2] - m[2][1]) / s};
    } else if (m[1][1] > m[2][2]) {
        float s = std::sqrt(1 + m[1][1] - m[0][0] - m[2][2]) * 2;
        q = {(m[0][1] + m[1][0]) / s, s / 4, (m[1][2] + m[2][1]) / s, (m[2][0] - m[0][2]) / s};
    } else {
        float s = std::sqrt(1 + m[2][2] - m[0][0] - m[1][1]) * 2;
        q = {(m[2][0] + m[0][2]) / s, (m[1][2] + m[2][1]) / s, s / 4, (m[0][1] - m[1][0]) / s};
    }
    return q;
}

void turn_of(Quat q, float m[4][4]) {
    float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    q = {q.x / n, q.y / n, q.z / n, q.w / n};
    m[0][0] = 1 - 2 * (q.y * q.y + q.z * q.z);
    m[0][1] = 2 * (q.x * q.y + q.z * q.w);
    m[0][2] = 2 * (q.x * q.z - q.y * q.w);
    m[1][0] = 2 * (q.x * q.y - q.z * q.w);
    m[1][1] = 1 - 2 * (q.x * q.x + q.z * q.z);
    m[1][2] = 2 * (q.y * q.z + q.x * q.w);
    m[2][0] = 2 * (q.x * q.z + q.y * q.w);
    m[2][1] = 2 * (q.y * q.z - q.x * q.w);
    m[2][2] = 1 - 2 * (q.x * q.x + q.y * q.y);
}

// The camera's own axes may be mirrored (the PS2's y goes down): the turn between two views is what is interpolated,
// so the mirror stays as it is.
bool move_camera(const RenderCamera &a, const RenderCamera &b, float t, float step, RenderCamera &out) {
    float turn[4][4] = {}; // b = turn * a
    for (int c = 0; c < 3; c++)
        for (int r = 0; r < 3; r++)
            for (int k = 0; k < 3; k++)
                turn[c][r] += b.view[k][r] * a.view[k][c];
    Quat q = quat_of(turn);
    if (q.w < 0)
        q = {-q.x, -q.y, -q.z, -q.w};
    float s = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z);
    float angle = 2 * std::atan2(s, q.w);
    auto place = [](const RenderCamera &c, float p[3]) {
        for (int i = 0; i < 3; i++)
            p[i] = -(c.view[i][0] * c.view[3][0] + c.view[i][1] * c.view[3][1] + c.view[i][2] * c.view[3][2]);
    };
    float pa[3], pb[3], far = 0;
    place(a, pa);
    place(b, pb);
    for (int i = 0; i < 3; i++)
        far += (pb[i] - pa[i]) * (pb[i] - pa[i]);
    out = b;
    if (angle > MAX_TURN || std::sqrt(far) > MAX_SPEED * step)
        return false;
    float part[4][4];
    if (s > 1e-7f) {
        float half = angle * t / 2, k = std::sin(half) / s;
        turn_of({q.x * k, q.y * k, q.z * k, std::cos(half)}, part);
    } else {
        turn_of({0, 0, 0, 1}, part);
    }
    for (int c = 0; c < 3; c++)
        for (int r = 0; r < 3; r++) {
            out.view[c][r] = 0;
            for (int k = 0; k < 3; k++)
                out.view[c][r] += part[k][r] * a.view[c][k];
        }
    float p[3];
    for (int i = 0; i < 3; i++)
        p[i] = lerp(pa[i], pb[i], t);
    for (int r = 0; r < 3; r++)
        out.view[3][r] = -(out.view[0][r] * p[0] + out.view[1][r] * p[1] + out.view[2][r] * p[2]);
    for (int i = 0; i < 2; i++) {
        out.focal[i] = lerp(a.focal[i], b.focal[i], t);
        out.centre[i] = lerp(a.centre[i], b.centre[i], t);
    }
    return true;
}

bool jumped(const Matrix &a, const Matrix &b, float step) {
    float far = 0, along = 0, la = 0, lb = 0;
    for (int i = 0; i < 3; i++)
        far += (b.m[3][i] - a.m[3][i]) * (b.m[3][i] - a.m[3][i]);
    for (int c = 0; c < 3; c++)
        for (int r = 0; r < 3; r++) {
            along += a.m[c][r] * b.m[c][r];
            la += a.m[c][r] * a.m[c][r];
            lb += b.m[c][r] * b.m[c][r];
        }
    if (std::sqrt(far) > MAX_SPEED * step)
        return true;
    if (la <= 0 || lb <= 0) // (hidden in one of them)
        return true;
    // For turns times a scale this is (1 + 2 cos) / 3.
    return along / std::sqrt(la * lb) < (1 + 2 * std::cos(MAX_TURN)) / 3;
}

struct IdHash {
    size_t operator()(const RenderId &i) const {
        return size_t((i.owner * 0x9E3779B97F4A7C15ull) ^ (uint64_t(i.part) << 32 | i.pass) * 0xC2B2AE3D27D4EB4Full);
    }
};
struct IdSame {
    bool operator()(const RenderId &a, const RenderId &b) const {
        return a.owner == b.owner && a.part == b.part && a.pass == b.pass;
    }
};

} // namespace

Moved move_between(const Frame *before, const Frame &now, float t) {
    Moved out;
    for (auto &c : now.cameras)
        out.cameras.push_back(c.camera);
    out.bones = now.bones;
    for (auto &i : now.instances)
        out.instances.push_back(i.in);
    if (!before || t >= 1)
        return out;
    float step = now.info.step_seconds > 0 ? now.info.step_seconds : 1.0f / 60;

    // A cut camera is a cut for all it sees: what stands still in the world must not slide.
    std::vector<uint8_t> camera_cut(now.cameras.size(), 1);
    for (size_t i = 0; i < now.cameras.size(); i++) {
        if (now.cameras[i].camera.cut)
            continue;
        for (auto &b : before->cameras)
            if (b.id == now.cameras[i].id) {
                camera_cut[i] = !move_camera(b.camera, now.cameras[i].camera, t, step, out.cameras[i]);
                break;
            }
    }

    std::unordered_map<RenderId, uint32_t, IdHash, IdSame> was; // ~0: two things say they are the same one
    for (uint32_t i = 0; i < before->instances.size(); i++) {
        auto r = was.emplace(before->instances[i].in.id, i);
        if (!r.second)
            r.first->second = ~0u;
    }
    std::unordered_map<RenderId, uint32_t, IdHash, IdSame> twice;
    for (auto &i : now.instances)
        twice[i.in.id]++;
    for (size_t i = 0; i < now.instances.size(); i++) {
        const SceneInstance &b = now.instances[i];
        auto found = was.find(b.in.id);
        if (found == was.end() || found->second == ~0u || twice[b.in.id] > 1 || b.in.id.owner == 0) {
            out.unpaired++;
            continue;
        }
        const SceneInstance &a = before->instances[found->second];
        bool cut = b.in.cut || camera_cut[b.in.camera] || a.in.bone_count != b.in.bone_count || !b.in.bone_count ||
                   jumped(before->bones[a.first_bone], now.bones[b.first_bone], step);
        if (cut) {
            out.cut++;
            continue;
        }
        out.paired++;
        for (uint32_t k = 0; k < b.in.bone_count; k++) {
            const Matrix &ma = before->bones[a.first_bone + k], &mb = now.bones[b.first_bone + k];
            if (ma.m[3][3] == 0 || mb.m[3][3] == 0 || jumped(ma, mb, step))
                continue;
            Matrix &m = out.bones[b.first_bone + k];
            for (int c = 0; c < 4; c++)
                for (int r = 0; r < 4; r++)
                    m.m[c][r] = lerp(ma.m[c][r], mb.m[c][r], t);
        }
        RenderInstance &o = out.instances[i];
        for (int k = 0; k < 4; k++) {
            o.tint[k] = lerp(a.in.tint[k], b.in.tint[k], t);
            if (a.in.point_light[3] > 0 && b.in.point_light[3] > 0)
                o.point_light[k] = lerp(a.in.point_light[k], b.in.point_light[k], t);
        }
        for (int c = 0; c < 4; c++)
            for (int r = 0; r < 4; r++)
                o.projection[c][r] = lerp(a.in.projection[c][r], b.in.projection[c][r], t);
        o.state.fix = lerp(a.in.state.fix, b.in.state.fix, t);
    }
    return out;
}

} // namespace render
