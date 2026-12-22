// Pictures between two steps of the game: each thing found in the frame before by who it is, and put part of the way.
#include "scene.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace render {

namespace {

// In a step of 1/60 s, in the game's units (the player runs some tens in one). A thing that goes this far or further, and
// much further than in the step before, was put somewhere else; a thing thrown is only fast.
constexpr float LEAST_JUMP = 100.0f;
constexpr float MUCH_FURTHER = 4.0f;
constexpr float MOST_MOVED = 1000.0f; // no movement whatever it did before (a stage is some tens of thousands across)
constexpr float MAX_TURN = 0.8f;      // radians in a step (Holyland's INTERP_MAX_TURN)
constexpr float MAX_LIMB_TURN = 2.0f; // of a few bones among many: an attack's arm, a runner's feet
constexpr float SAME_SPIN = 0.2f;     // radians: a wheel turns as far in this step as in the last; a random turn does not
constexpr float LEAST_ARC = 0.25f;    // radians: more than this goes round an arc, less in a line
constexpr float MOST_TILT = 1.0f;     // radians: as far up or down as the game lets the player look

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

float steps_of(const Frame &now) { return now.info.step_seconds > 0 ? now.info.step_seconds * 60 : 1.0f; }

bool jump(float moved, float moved_before, float steps) {
    return moved > MOST_MOVED * steps || (moved > LEAST_JUMP * steps && moved > MUCH_FURTHER * moved_before);
}

void eye_of(const RenderCamera &c, float p[3]) {
    for (int i = 0; i < 3; i++)
        p[i] = -(c.view[i][0] * c.view[3][0] + c.view[i][1] * c.view[3][1] + c.view[i][2] * c.view[3][2]);
}

void put_eye(RenderCamera &c, const float p[3]) {
    for (int r = 0; r < 3; r++)
        c.view[3][r] = -(c.view[0][r] * p[0] + c.view[1][r] * p[1] + c.view[2][r] * p[2]);
}

// The camera's own axes may be mirrored (the PS2's y goes down): the turn between two views is what is interpolated,
// so the mirror stays as it is.
Quat turn_between(const RenderCamera &a, const RenderCamera &b, float &angle) {
    float turn[4][4] = {}; // b = turn * a
    for (int c = 0; c < 3; c++)
        for (int r = 0; r < 3; r++)
            for (int k = 0; k < 3; k++)
                turn[c][r] += b.view[k][r] * a.view[k][c];
    Quat q = quat_of(turn);
    if (q.w < 0)
        q = {-q.x, -q.y, -q.z, -q.w};
    angle = 2 * std::atan2(std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z), q.w);
    return q;
}

void move_camera(const RenderCamera &a, const RenderCamera &b, float t, RenderCamera &out) {
    float angle, part[4][4];
    Quat q = turn_between(a, b, angle);
    float s = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z);
    if (s > 1e-7f) {
        float half = angle * t / 2, k = std::sin(half) / s;
        turn_of({q.x * k, q.y * k, q.z * k, std::cos(half)}, part);
    } else {
        turn_of({0, 0, 0, 1}, part);
    }
    out = b;
    for (int c = 0; c < 3; c++)
        for (int r = 0; r < 3; r++) {
            out.view[c][r] = 0;
            for (int k = 0; k < 3; k++)
                out.view[c][r] += part[k][r] * a.view[c][k];
        }
    float pa[3], pb[3], p[3];
    eye_of(a, pa);
    eye_of(b, pb);
    for (int i = 0; i < 3; i++)
        p[i] = lerp(pa[i], pb[i], t);
    put_eye(out, p);
    for (int i = 0; i < 2; i++) {
        out.focal[i] = lerp(a.focal[i], b.focal[i], t);
        out.centre[i] = lerp(a.centre[i], b.centre[i], t);
    }
}

// The view turned about its eye as the game turns the player's: right about the world's upright axis, then up about the
// view's own level one, no further than the game goes. In the eye's space x is right, y down and z ahead.
void turn_camera(RenderCamera &c, Turn turn) {
    float eye[3];
    eye_of(c, eye);
    float d[3] = {c.view[1][0], c.view[1][1], c.view[1][2]}; // the world's upright axis, pointing down
    if (d[1] < 0)
        for (float &x : d)
            x = -x;
    float tilt = std::atan2(-d[2], d[1]);
    float up = std::clamp(tilt + turn.up, std::min(-MOST_TILT, tilt), std::max(MOST_TILT, tilt)) - tilt;
    float half = -turn.right / 2, k = std::sin(half);
    float round[4][4], over[4][4];
    turn_of({d[0] * k, d[1] * k, d[2] * k, std::cos(half)}, round);
    turn_of({std::sin(-up / 2), 0, 0, std::cos(up / 2)}, over);
    for (int col = 0; col < 3; col++) {
        float v[3] = {}, w[3] = {};
        for (int r = 0; r < 3; r++)
            for (int i = 0; i < 3; i++)
                v[r] += round[i][r] * c.view[col][i];
        for (int r = 0; r < 3; r++)
            for (int i = 0; i < 3; i++)
                w[r] += over[i][r] * v[i];
        for (int r = 0; r < 3; r++)
            c.view[col][r] = w[r];
    }
    put_eye(c, eye);
}

// How far the axes turned from one to the other, in radians
float turn_from(const Matrix &a, const Matrix &b) {
    float along = 0, la = 0, lb = 0;
    for (int c = 0; c < 3; c++)
        for (int r = 0; r < 3; r++) {
            along += a.m[c][r] * b.m[c][r];
            la += a.m[c][r] * a.m[c][r];
            lb += b.m[c][r] * b.m[c][r];
        }
    if (la <= 0 || lb <= 0)
        return 0; // (shrunk to nothing)
    // For turns times a scale `along` is (1 + 2 cos) / 3.
    return std::acos(std::clamp((3 * along / std::sqrt(la * lb) - 1) / 2, -1.0f, 1.0f));
}

float length_of(const float v[3]) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

Matrix lerp(const Matrix &a, const Matrix &b, float t) {
    Matrix m;
    for (int c = 0; c < 4; c++)
        for (int r = 0; r < 4; r++)
            m.m[c][r] = lerp(a.m[c][r], b.m[c][r], t);
    float long_a[3], long_b[3];
    for (int c = 0; c < 3; c++) {
        long_a[c] = length_of(a.m[c]);
        long_b[c] = length_of(b.m[c]);
    }
    if (long_a[0] > 0 && long_a[1] > 0 && long_a[2] > 0 && long_b[0] > 0 && long_b[1] > 0 && long_b[2] > 0 &&
        turn_from(a, b) > LEAST_ARC) {
        // b = turn * a, so a mirrored thing stays mirrored
        float turn[4][4] = {}, part[4][4];
        for (int c = 0; c < 3; c++)
            for (int r = 0; r < 3; r++)
                for (int k = 0; k < 3; k++)
                    turn[c][r] += b.m[k][r] / long_b[k] * a.m[k][c] / long_a[k];
        Quat q = quat_of(turn);
        if (q.w < 0)
            q = {-q.x, -q.y, -q.z, -q.w};
        float s = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z), half = std::atan2(s, q.w) * t;
        if (s > 1e-6f) {
            float k = std::sin(half) / s;
            turn_of({q.x * k, q.y * k, q.z * k, std::cos(half)}, part);
            for (int c = 0; c < 3; c++)
                for (int r = 0; r < 3; r++)
                    m.m[c][r] = part[0][r] * a.m[c][0] + part[1][r] * a.m[c][1] + part[2][r] * a.m[c][2];
        }
    }
    // (half way through a turn the axes come out too short)
    for (int c = 0; c < 3; c++) {
        float is = length_of(m.m[c]), want = lerp(long_a[c], long_b[c], t);
        if (is > 0)
            for (int r = 0; r < 3; r++)
                m.m[c][r] *= want / is;
    }
    return m;
}

Matrix times(const float a[4][4], const Matrix &b) {
    Matrix m;
    for (int c = 0; c < 4; c++)
        for (int r = 0; r < 4; r++)
            m.m[c][r] = a[0][r] * b.m[c][0] + a[1][r] * b.m[c][1] + a[2][r] * b.m[c][2] + a[3][r] * b.m[c][3];
    return m;
}

// The inverse of a view (a turn and a move), or of its turn alone
Matrix undo(const RenderCamera &c, bool turn_only) {
    Matrix m{};
    float eye[3] = {};
    if (!turn_only)
        eye_of(c, eye);
    for (int col = 0; col < 3; col++)
        for (int r = 0; r < 3; r++)
            m.m[col][r] = c.view[r][col];
    for (int r = 0; r < 3; r++)
        m.m[3][r] = eye[r];
    m.m[3][3] = 1;
    return m;
}

const RenderCamera *world_camera(const Frame &f) {
    for (auto &c : f.cameras)
        if (c.id == RENDER_WORLD_CAMERA)
            return &c.camera;
    return nullptr;
}

// A bone as it is to what it goes along with: the weapon's in the eye's space, the sky's turned as in the world.
struct Along {
    bool other = false; // else in the world, as it is
    bool turn_only = false;
    Matrix by{};
    Along(RenderFollows follows, const RenderCamera *view, bool back) {
        if (follows == RENDER_IN_WORLD || !view)
            return;
        other = true;
        turn_only = follows == RENDER_ROUND_THE_EYE;
        if (turn_only != back)
            by = undo(*view, turn_only);
        else
            memcpy(by.m, view->view, sizeof by.m);
        if (turn_only)
            by.m[3][0] = by.m[3][1] = by.m[3][2] = 0;
    }
    Matrix of(const Matrix &bone) const {
        if (!other)
            return bone;
        Matrix m = times(by.m, bone);
        if (turn_only) // (where the sky's middle is stays the eye's)
            memcpy(m.m[3], bone.m[3], sizeof m.m[3]);
        m.m[3][3] = bone.m[3][3];
        return m;
    }
};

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

Links link_frames(const Frame *before, const Frame &now) {
    Links out;
    out.cameras.resize(now.cameras.size());
    out.instances.resize(now.instances.size());
    if (!before || now.cut) {
        out.unpaired = uint32_t(now.instances.size());
        return out;
    }
    const float steps = steps_of(now);
    auto of_before = [&](const std::vector<Link> &links, int32_t i) {
        return size_t(i) < links.size() ? links[size_t(i)] : Link{};
    };

    for (size_t i = 0; i < now.cameras.size(); i++) {
        const RenderCamera &b = now.cameras[i].camera;
        Link &link = out.cameras[i];
        for (size_t k = 0; k < before->cameras.size(); k++) {
            if (before->cameras[k].id != now.cameras[i].id)
                continue;
            const RenderCamera &a = before->cameras[k].camera;
            float angle, pa[3], pb[3];
            turn_between(a, b, angle);
            eye_of(a, pa);
            eye_of(b, pb);
            for (int r = 0; r < 3; r++)
                pb[r] -= pa[r];
            link.before = int32_t(k);
            link.moved = length_of(pb);
            link.cut = b.cut || angle > MAX_TURN || jump(link.moved, of_before(before->links.cameras, link.before).moved, steps);
            break;
        }
    }

    std::unordered_map<RenderId, int32_t, IdHash, IdSame> was, twice; // was: -1: two things say they are the same one
    was.reserve(before->instances.size());
    twice.reserve(now.instances.size());
    std::unordered_map<uint64_t, int32_t> blobs; // a shadow, by whose it is
    for (size_t i = 0; i < before->instances.size(); i++) {
        const RenderInstance &a = before->instances[i].in;
        auto r = was.emplace(a.id, int32_t(i));
        if (!r.second)
            r.first->second = -1;
        if (a.shade == RENDER_SHADE_PROJECTED)
            blobs.emplace(a.id.owner, int32_t(i));
    }
    for (auto &i : now.instances)
        twice[i.in.id]++;
    const RenderCamera *view_before = world_camera(*before), *view_now = world_camera(now);
    for (size_t i = 0; i < now.instances.size(); i++) {
        const SceneInstance &b = now.instances[i];
        Link &link = out.instances[i];
        const Link &camera = out.cameras[b.in.camera];
        auto found = was.find(b.in.id);
        if (found == was.end() || found->second < 0 || twice[b.in.id] > 1 || b.in.id.owner == 0) {
            out.unpaired++;
            auto blob = blobs.find(b.in.id.owner);
            if (b.in.shade == RENDER_SHADE_PROJECTED && blob != blobs.end() && camera.before >= 0 && !camera.cut)
                link.blob = blob->second;
            continue;
        }
        const SceneInstance &a = before->instances[size_t(found->second)];
        link.before = found->second;
        // A cut camera is a cut for all it sees: what stands still in the world must not slide.
        link.cut = b.in.cut || camera.before < 0 || camera.cut || a.in.bone_count != b.in.bone_count || !b.in.bone_count;
        if (!link.cut) {
            const Link was_so = of_before(before->links.instances, link.before);
            const Along from(a.in.follows, view_before, false), to(b.in.follows, view_now, false);
            float first[3] = {};
            bool any = false;
            uint32_t bones = 0, spun = 0;
            for (uint32_t k = 0; k < b.in.bone_count && !link.cut; k++) {
                const Matrix &ga = before->bones[a.first_bone + k], &gb = now.bones[b.first_bone + k];
                if (ga.m[3][3] == 0 || gb.m[3][3] == 0)
                    continue; // (hidden in one of them)
                bones++;
                if (!to.other && !memcmp(&ga, &gb, sizeof ga)) {
                    any = true;
                    if (length_of(first) > link.bent)
                        link.bent = length_of(first);
                    continue;
                }
                const Matrix ma = from.of(ga), mb = to.of(gb);
                float d[3];
                for (int r = 0; r < 3; r++)
                    d[r] = mb.m[3][r] - ma.m[3][r];
                if (!any) {
                    memcpy(first, d, sizeof first);
                    link.moved = length_of(d);
                }
                any = true;
                for (int r = 0; r < 3; r++)
                    d[r] -= first[r];
                link.bent = std::max(link.bent, length_of(d));
                const float turned = turn_from(ma, mb);
                spun += turned > MAX_TURN;
                link.spin = b.in.bone_count == 1 ? turned : 0;
                link.cut = b.in.bone_count > 1 && turned > MAX_LIMB_TURN;
            }
            // A few fast limbs are a movement; all of it turned at once was put there (no limb jumps alone).
            link.cut |= b.in.bone_count > 1 && spun * 2 > bones;
            link.turn_jumps = link.spin > MAX_TURN && std::fabs(link.spin - was_so.spin) > SAME_SPIN;
            if (b.in.follows != RENDER_ROUND_THE_EYE) // (a quake throws the sky about by hundreds)
                link.cut |= jump(link.moved, was_so.moved, steps) || jump(link.bent, was_so.bent, steps);
        }
    }
    // A shadow jumps when what throws it does.
    std::unordered_map<uint64_t, bool> jumped;
    for (size_t i = 0; i < now.instances.size(); i++)
        if (now.instances[i].in.shade != RENDER_SHADE_PROJECTED)
            jumped[now.instances[i].in.id.owner] |= out.instances[i].before < 0 || out.instances[i].cut;
    for (size_t i = 0; i < now.instances.size(); i++) {
        Link &link = out.instances[i];
        if (now.instances[i].in.shade == RENDER_SHADE_PROJECTED) {
            auto whose = jumped.find(now.instances[i].in.id.owner);
            if (whose != jumped.end() && whose->second) {
                link.cut = true;
                link.blob = -1;
            }
        }
        if (link.before >= 0)
            (link.cut ? out.cut : out.paired)++;
    }
    return out;
}

Moved move_between(const Frame *before, const Frame &now, const Links &links, float t, Turn turn) {
    Moved out;
    for (auto &c : now.cameras)
        out.cameras.push_back(c.camera);
    out.bones = now.bones;
    for (auto &i : now.instances)
        out.instances.push_back(i.in);
    out.paired = links.paired;
    out.cut = links.cut;
    out.unpaired = links.unpaired;
    if (!before || t >= 1) {
        before = nullptr;
        if (!turn.any())
            return out;
    }

    size_t world = now.cameras.size();
    for (size_t i = 0; i < now.cameras.size(); i++) {
        const Link &link = links.cameras[i];
        if (before && link.before >= 0 && !link.cut)
            move_camera(before->cameras[size_t(link.before)].camera, now.cameras[i].camera, t, out.cameras[i]);
        if (now.cameras[i].id == RENDER_WORLD_CAMERA) {
            if (world == now.cameras.size())
                world = i;
            if (turn.any())
                turn_camera(out.cameras[i], turn);
        }
    }
    const RenderCamera *view_before = before ? world_camera(*before) : nullptr, *view_now = nullptr, *view = nullptr;
    if (world < now.cameras.size()) {
        view_now = &now.cameras[world].camera;
        view = &out.cameras[world];
    }

    for (size_t i = 0; i < now.instances.size(); i++) {
        const SceneInstance &b = now.instances[i];
        const Link &link = links.instances[i];
        RenderInstance &o = out.instances[i];
        const SceneInstance *a =
            before && link.before >= 0 && !link.cut ? &before->instances[size_t(link.before)] : nullptr;
        const Along to(b.in.follows, view_now, false), back(b.in.follows, view, true);
        if (a || to.other) {
            const Along from(a ? a->in.follows : RENDER_IN_WORLD, view_before, false);
            auto part = [&](const Matrix &was, const Matrix &is) {
                Matrix m = lerp(was, is, t);
                if (link.turn_jumps)
                    memcpy(m.m, is.m, 3 * sizeof m.m[0]);
                return m;
            };
            for (uint32_t k = 0; k < b.in.bone_count; k++) {
                const Matrix &mb = now.bones[b.first_bone + k];
                Matrix &m = out.bones[b.first_bone + k];
                if (mb.m[3][3] == 0)
                    continue;
                const Matrix *ma = a ? &before->bones[a->first_bone + k] : nullptr;
                if (ma && ma->m[3][3] == 0)
                    ma = nullptr;
                if (to.other)
                    m = back.of(ma ? part(from.of(*ma), to.of(mb)) : to.of(mb));
                else if (ma && memcmp(ma, &mb, sizeof mb))
                    m = part(*ma, mb);
            }
        }
        if (b.in.shade == RENDER_SHADE_ENVIRONMENT && view_now) { // (kept in the eye's axes)
            const Matrix now_back = undo(*view_now, true);
            float e[3] = {}, length;
            for (int r = 0; r < 3; r++)
                for (int c = 0; c < 3; c++)
                    e[r] += now_back.m[c][r] * b.in.environment_eye[c];
            if (a && view_before) {
                const Matrix then_back = undo(*view_before, true);
                for (int r = 0; r < 3; r++) {
                    float was = 0;
                    for (int c = 0; c < 3; c++)
                        was += then_back.m[c][r] * a->in.environment_eye[c];
                    e[r] = lerp(was, e[r], t);
                }
            }
            length = length_of(e);
            for (int r = 0; r < 3 && length > 0; r++)
                o.environment_eye[r] =
                    (view->view[0][r] * e[0] + view->view[1][r] * e[1] + view->view[2][r] * e[2]) / length;
        }
        const RenderInstance *blob = a ? &a->in : before && link.blob >= 0 ? &before->instances[size_t(link.blob)].in : nullptr;
        if (b.in.shade == RENDER_SHADE_PROJECTED && blob) {
            for (int c = 0; c < 4; c++)
                for (int r = 0; r < 4; r++)
                    o.projection[c][r] = lerp(blob->projection[c][r], b.in.projection[c][r], t);
        }
        if (!a)
            continue;
        for (int k = 0; k < 4; k++) {
            o.tint[k] = lerp(a->in.tint[k], b.in.tint[k], t);
            if (a->in.point_light[3] > 0 && b.in.point_light[3] > 0)
                o.point_light[k] = lerp(a->in.point_light[k], b.in.point_light[k], t);
        }
        o.state.fix = lerp(a->in.state.fix, b.in.state.fix, t);
    }
    return out;
}

} // namespace render
