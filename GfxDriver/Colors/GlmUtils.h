#pragma once

#include <glm/vec4.hpp>

namespace gfx {

// Color conversion using glm::vec4
glm::vec4 HLSAtoRGBA(float h, float l, float s, float a);

}  // namespace gfx
