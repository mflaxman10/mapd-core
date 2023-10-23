#pragma once

#include "GfxDriver/Resources/Types.h"
#include "GfxDriver/ShaderCompiler/GlslStructBuilder.h"

namespace QueryRenderer {
void generate_line_interface_blocks(gfx::GlslStructBuilder& geometry_inputs,
                                    gfx::GlslStructBuilder& fragment_inputs,
                                    bool has_accumulator);
};  // namespace QueryRenderer
