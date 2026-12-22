// The menu's triangles on the CPU (ui_pixels.hpp)
#include "ui_pixels.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace ui {
namespace {

using Colour = std::array<float, 4>; // premultiplied, 0 to 255

Colour texel(const TextureUpload &t, int x, int y) {
    x = std::clamp(x, 0, t.width - 1);
    y = std::clamp(y, 0, t.height - 1);
    const uint8_t *p = &t.rgba[(size_t(y) * size_t(t.width) + size_t(x)) * 4];
    return {float(p[0]), float(p[1]), float(p[2]), float(p[3])};
}

Colour sampled(const TextureUpload &t, float u, float v) {
    const float x = u * float(t.width) - 0.5f, y = v * float(t.height) - 0.5f;
    const float left = std::floor(x), top = std::floor(y), fx = x - left, fy = y - top;
    const Colour a = texel(t, int(left), int(top)), b = texel(t, int(left) + 1, int(top));
    const Colour c = texel(t, int(left), int(top) + 1), d = texel(t, int(left) + 1, int(top) + 1);
    Colour out;
    for (size_t i = 0; i < 4; i++) {
        out[i] = (a[i] * (1 - fx) + b[i] * fx) * (1 - fy) + (c[i] * (1 - fx) + d[i] * fx) * fy;
    }
    return out;
}

void blend(uint32_t &pixel, const Colour &c) {
    const float keep = 1 - c[3] / 255;
    uint32_t out = 0xFF000000u;
    for (int i = 0; i < 3; i++) {
        const float under = float((pixel >> (8 * i)) & 0xFF);
        out |= uint32_t(std::clamp(c[size_t(i)] + under * keep + 0.5f, 0.0f, 255.0f)) << (8 * i);
    }
    pixel = out;
}

struct Point {
    double x, y;
    const Vertex *v;
};

// Twice the area of a, b and (x, y): above 0 inside of the edge
double edge(const Point &a, const Point &b, double x, double y) {
    return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x);
}

// Of two triangles that share an edge, one has the points on it (the top and left edges', as a GPU's)
bool owns(const Point &a, const Point &b) { return a.y == b.y ? b.x > a.x : b.y < a.y; }

} // namespace

void PixelDrawer::draw(const Frame &frame, uint32_t *pixels, int width, int height) {
    for (const TextureUpload &upload : frame.uploads) {
        textures_[upload.id] = upload;
    }
    for (const Draw &draw : frame.draws) {
        const TextureUpload *texture = nullptr;
        if (draw.texture != 0) {
            auto found = textures_.find(draw.texture);
            if (found == textures_.end()) {
                continue;
            }
            texture = &found->second;
        }
        int x0 = 0, y0 = 0, x1 = width, y1 = height;
        if (draw.clipped) {
            x0 = std::max(x0, draw.clip.x);
            y0 = std::max(y0, draw.clip.y);
            x1 = std::min(x1, draw.clip.x + draw.clip.width);
            y1 = std::min(y1, draw.clip.y + draw.clip.height);
        }
        for (uint32_t i = 0; i + 2 < draw.index_count; i += 3) {
            Point p[3];
            for (uint32_t k = 0; k < 3; k++) {
                const Vertex &v = frame.vertices[draw.vertex_offset + frame.indices[draw.first_index + i + k]];
                p[k] = {double(v.x + draw.translate_x), double(v.y + draw.translate_y), &v};
            }
            double area = edge(p[0], p[1], p[2].x, p[2].y);
            if (area == 0) {
                continue;
            }
            if (area < 0) {
                std::swap(p[1], p[2]);
                area = -area;
            }
            const int left = std::max(x0, int(std::floor(std::min({p[0].x, p[1].x, p[2].x}))));
            const int right = std::min(x1, int(std::ceil(std::max({p[0].x, p[1].x, p[2].x}))));
            const int top = std::max(y0, int(std::floor(std::min({p[0].y, p[1].y, p[2].y}))));
            const int bottom = std::min(y1, int(std::ceil(std::max({p[0].y, p[1].y, p[2].y}))));
            const bool own[3] = {owns(p[1], p[2]), owns(p[2], p[0]), owns(p[0], p[1])};
            for (int y = top; y < bottom; y++) {
                for (int x = left; x < right; x++) {
                    const double cx = x + 0.5, cy = y + 0.5;
                    const double w[3] = {edge(p[1], p[2], cx, cy), edge(p[2], p[0], cx, cy), edge(p[0], p[1], cx, cy)};
                    if (w[0] < 0 || w[1] < 0 || w[2] < 0 || (w[0] == 0 && !own[0]) || (w[1] == 0 && !own[1]) ||
                        (w[2] == 0 && !own[2])) {
                        continue;
                    }
                    Colour c{};
                    float u = 0, v = 0;
                    for (int k = 0; k < 3; k++) {
                        const float part = float(w[k] / area);
                        const Vertex &from = *p[k].v;
                        c[0] += part * float(from.r);
                        c[1] += part * float(from.g);
                        c[2] += part * float(from.b);
                        c[3] += part * float(from.a);
                        u += part * from.u;
                        v += part * from.v;
                    }
                    if (texture != nullptr) {
                        const Colour t = sampled(*texture, u, v);
                        for (size_t k = 0; k < 4; k++) {
                            c[k] *= t[k] / 255;
                        }
                    }
                    blend(pixels[size_t(y) * size_t(width) + size_t(x)], c);
                }
            }
        }
    }
    for (TextureId id : frame.releases) {
        textures_.erase(id);
    }
}

} // namespace ui
