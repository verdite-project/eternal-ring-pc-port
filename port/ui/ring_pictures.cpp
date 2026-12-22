// The menu's rings (ring_pictures.hpp)
#include "ring_pictures.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace ui {
namespace {

constexpr std::string_view prefix = "ring/", lit_mark = "-lit", suffix = ".tex";
constexpr int MOST_PIXELS = 1024;

struct Colour {
    float r, g, b;
};

// A stone for each section (settings_rows.cpp's tab ids) and for the title
constexpr struct {
    std::string_view name;
    Colour stone;
} rings[] = {
    {"title", {0.62f, 0.86f, 0.90f}},   {"graphics", {0.93f, 0.90f, 0.78f}}, {"sound", {0.36f, 0.80f, 0.52f}},
    {"controls", {0.95f, 0.66f, 0.26f}}, {"bindings", {0.90f, 0.33f, 0.28f}}, {"gameplay", {0.34f, 0.60f, 0.95f}},
    {"cheats", {0.99f, 0.84f, 0.30f}},  {"report", {0.94f, 0.56f, 0.68f}},  {"quit", {0.72f, 0.46f, 0.88f}},
};

struct Named {
    Colour stone;
    bool lit;
    int pixels;
};

std::optional<Named> parse(std::string_view source) {
    if (source.substr(0, prefix.size()) != prefix || source.size() < prefix.size() + suffix.size() ||
        source.substr(source.size() - suffix.size()) != suffix) {
        return std::nullopt;
    }
    source = source.substr(prefix.size(), source.size() - prefix.size() - suffix.size());
    const size_t dash = source.rfind('-');
    if (dash == std::string_view::npos) {
        return std::nullopt;
    }
    Named named{};
    named.pixels = std::atoi(std::string(source.substr(dash + 1)).c_str());
    source = source.substr(0, dash);
    if (source.size() > lit_mark.size() && source.substr(source.size() - lit_mark.size()) == lit_mark) {
        named.lit = true;
        source = source.substr(0, source.size() - lit_mark.size());
    }
    for (const auto &ring : rings) {
        if (ring.name == source && named.pixels > 0 && named.pixels <= MOST_PIXELS) {
            named.stone = ring.stone;
            return named;
        }
    }
    return std::nullopt;
}

struct Pixel {
    float r = 0, g = 0, b = 0, a = 0; // premultiplied
    void over(Colour c, float cover) {
        cover = std::clamp(cover, 0.0f, 1.0f);
        r = std::clamp(c.r, 0.0f, 1.0f) * cover + r * (1 - cover);
        g = std::clamp(c.g, 0.0f, 1.0f) * cover + g * (1 - cover);
        b = std::clamp(c.b, 0.0f, 1.0f) * cover + b * (1 - cover);
        a = cover + a * (1 - cover);
    }
};

Colour scaled(Colour c, float by) { return {c.r * by, c.g * by, c.b * by}; }
Colour mixed(Colour a, Colour b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

constexpr Colour GOLD = {0.80f, 0.64f, 0.38f}, GOLD_LIGHT = {1.0f, 0.92f, 0.70f}, WHITE = {1, 1, 1};

// The picture is a square of side 1 with (0, 0) in its middle: the band below, the stone in its setting on top
constexpr float BAND_Y = 0.13f, BAND_RADIUS = 0.285f, BAND_HALF = 0.047f;
constexpr float STONE_Y = -0.235f, STONE_RADIUS = 0.165f, SETTING = 0.035f;

// Light from above, a little from the left
float light_on(float nx, float ny) { return std::clamp(nx * -0.45f + ny * -0.89f, -1.0f, 1.0f); }

Pixel ring_at(float x, float y, float pixel, const Named &named) {
    Pixel out;
    // the stone's glow behind everything
    const float to_stone = std::hypot(x, y - STONE_Y);
    if (named.lit) {
        const float glow = std::clamp(1 - to_stone / 0.40f, 0.0f, 1.0f);
        const float shown = glow * glow * 0.42f * std::clamp((0.5f - std::max(std::fabs(x), std::fabs(y))) * 12, 0.0f, 1.0f);
        out.over(named.stone, shown);
    }
    // the band: round in section, so it is lit across its width as well as around
    const float to_band = std::hypot(x, y - BAND_Y), across = (to_band - BAND_RADIUS) / BAND_HALF;
    const float band = (1 - std::fabs(across)) * BAND_HALF / pixel + 0.5f;
    if (band > 0 && to_band > 0) {
        const float bend = std::clamp(across, -1.0f, 1.0f);
        const float light = light_on(x / to_band * bend, (y - BAND_Y) / to_band * bend);
        const float shine = std::pow(std::clamp(light, 0.0f, 1.0f), 3.0f);
        Colour metal = mixed(scaled(GOLD, 0.62f + 0.42f * light), GOLD_LIGHT, shine * 0.65f);
        out.over(named.lit ? metal : scaled(metal, 0.62f), band);
    }
    // the setting round the stone, then the stone
    const float rim = (STONE_RADIUS + SETTING - to_stone) / pixel + 0.5f;
    if (rim > 0) {
        const float nx = to_stone > 0 ? x / to_stone : 0, ny = to_stone > 0 ? (y - STONE_Y) / to_stone : 0;
        const float light = light_on(nx, ny);
        Colour metal = mixed(scaled(GOLD, 0.70f + 0.40f * light), GOLD_LIGHT, std::clamp(light, 0.0f, 1.0f) * 0.4f);
        out.over(named.lit ? metal : scaled(metal, 0.62f), rim);
    }
    const float stone = (STONE_RADIUS - to_stone) / pixel + 0.5f;
    if (stone > 0) {
        // eight sides cut round a flat middle, each side as bright as it faces the light
        const float angle = std::atan2(y - STONE_Y, x), eighth = 3.14159265f / 4;
        const float side = (std::floor(angle / eighth) + 0.5f) * eighth;
        const float reach = to_stone * std::cos(angle - side) / STONE_RADIUS;
        const float facing = light_on(std::cos(side), std::sin(side));
        const float middle = std::clamp((0.56f - reach) * STONE_RADIUS / pixel + 0.5f, 0.0f, 1.0f);
        const float down = std::clamp((y - STONE_Y) / STONE_RADIUS, -1.0f, 1.0f); // (light gathers at the foot)
        Colour cut = scaled(named.stone, 0.60f + 0.34f * facing);
        cut = mixed(cut, WHITE, std::clamp(facing, 0.0f, 1.0f) * 0.22f);
        Colour top = scaled(named.stone, 0.78f + 0.26f * down);
        const float spark = std::clamp(1 - std::hypot(x + 0.045f, y - STONE_Y + 0.05f) / 0.05f, 0.0f, 1.0f);
        top = mixed(top, WHITE, spark * 0.85f);
        Colour c = mixed(cut, top, middle);
        if (!named.lit) { // asleep: its colour nearly gone
            const float grey = (c.r + c.g + c.b) / 3;
            c = scaled(mixed({grey, grey, grey}, c, 0.55f), 0.42f);
        }
        out.over(c, stone);
    }
    return out;
}

} // namespace

std::string ring_source(std::string_view name, bool lit, int pixels) {
    std::string out(prefix);
    out += name;
    out += lit ? lit_mark : "";
    return out + "-" + std::to_string(std::clamp(pixels, 1, MOST_PIXELS)) + std::string(suffix);
}

bool is_ring_source(std::string_view source) { return parse(source).has_value(); }

std::optional<TextureUpload> load_ring(std::string_view source) {
    const std::optional<Named> named = parse(source);
    if (!named) {
        return std::nullopt;
    }
    TextureUpload upload;
    upload.width = upload.height = named->pixels;
    upload.rgba.reserve(size_t(named->pixels) * size_t(named->pixels) * 4);
    const float pixel = 1.0f / float(named->pixels);
    for (int y = 0; y < named->pixels; y++) {
        for (int x = 0; x < named->pixels; x++) {
            // (four places a pixel: the stone's cuts have edges of their own)
            Pixel sum;
            for (int i = 0; i < 4; i++) {
                const Pixel p = ring_at((float(x) + 0.25f + 0.5f * float(i & 1)) * pixel - 0.5f,
                                        (float(y) + 0.25f + 0.5f * float(i >> 1)) * pixel - 0.5f, pixel, *named);
                sum.r += p.r, sum.g += p.g, sum.b += p.b, sum.a += p.a;
            }
            for (float v : {sum.r, sum.g, sum.b, sum.a}) {
                upload.rgba.push_back(uint8_t(std::clamp(v / 4 * 255 + 0.5f, 0.0f, 255.0f)));
            }
        }
    }
    return upload;
}

} // namespace ui
