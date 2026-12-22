// The menu's own pictures: a ring for each section, its stone in the section's colour, lit when the section is the one
// shown, and the large one beside the title. Drawn here from circles and light, at the size asked for, so they are
// sharp at any resolution. Named in the RML as "ring/<name>-<pixels>.tex" with a name of `rings` ("-lit" before the
// size: lit).
#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "ui_frame.h"

namespace ui {

// The picture's source name
std::string ring_source(std::string_view name, bool lit, int pixels);
bool is_ring_source(std::string_view source);
std::optional<TextureUpload> load_ring(std::string_view source);

} // namespace ui
