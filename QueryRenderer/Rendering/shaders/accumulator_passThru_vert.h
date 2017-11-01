#ifndef ACCUMULATOR_PASSTHRU_VERT_H_
#define ACCUMULATOR_PASSTHRU_VERT_H_

#include <string>

namespace QueryRenderer {
struct Accumulator_PassThru_vert {
  static const std::string source;
};

const std::string Accumulator_PassThru_vert::source = R"glsl(
// VERTEX SHADER
#version 450 core

in vec2 pos;
void main() {
  gl_Position = vec4(pos.x, pos.y, 0.5, 1.0);
}
)glsl";

}  // namespace QueryRenderer

#endif  // ACCUMULATOR_PASSTHRU_VERT_H_
