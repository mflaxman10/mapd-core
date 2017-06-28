#ifndef ACCUMULATORSCALE_2NDPASS_VERT_H_
#define ACCUMULATORSCALE_2NDPASS_VERT_H_

#include <string>

namespace QueryRenderer {
struct AccumulatorScale_2ndPass_vert {
  static const std::string source;
};

const std::string AccumulatorScale_2ndPass_vert::source = R"glsl(
    // VERTEX SHADER
    #version 450 core
    
    in vec2 pos;
    void main() {
        gl_Position = vec4(pos.x, pos.y, 0.5, 1.0);
    }

    )glsl";
}  // namespace QueryRenderer

#endif  // ACCUMULATORSCALE_2NDPASS_VERT_H_
