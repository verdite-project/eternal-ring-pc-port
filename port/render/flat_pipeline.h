// Pipelines for what is drawn over a finished picture or from one: the menu (ui.cpp), the screen shaders (screen.cpp).
#pragma once

#include "gpu.h"

namespace render {

struct ShaderCode {
    const uint32_t *words;
    size_t bytes;
};

// Triangles without vertex buffers, depth or a second sample onto one image of `format`; viewport and scissor are set
// while drawing. `premultiplied`: blended over what is there. Null: it could not be made, and the log says so.
VkPipeline make_flat_pipeline(Gpu &gpu, VkPipelineLayout layout, ShaderCode vertex_shader, ShaderCode fragment_shader,
                              VkFormat format, bool premultiplied, const char *what);

} // namespace render
