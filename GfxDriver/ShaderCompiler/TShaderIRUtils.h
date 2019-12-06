#pragma once

#include <glslang/Public/ShaderLang.h>

#include "Types.h"

namespace GfxDriver {

void rebind_tshader_function_calls(glslang::TShader& shader,
                                   const SubroutineMap& call_rebind_map);

}  // namespace GfxDriver
