#include "multiGpuComposite_vert.h"
#include "multiGpuCompositeAccumulator_frag.h"

namespace QueryRenderer {

const std::string MultiGpuComposite_vert::source = R"glsl(
// VERTEX SHADER
#version 450 core

in vec2 pos;
void main() {
  gl_Position = vec4(pos.x, pos.y, 0.5, 1.0);
}
)glsl";

const std::string MultiGpuCompositeAccumulator_frag::source = R"glsl(
#version 450 core

layout(location = 0) out vec4 color;

uniform usampler2DArray accumulatorSampler;
layout(r32ui, binding=0) uniform coherent uimage2DArray inTxPixelCounter;

uniform int numAccumTextures;

void main() {
  uint cnt;
  for (uint i=0; i<numAccumTextures; ++i) {
    cnt = texelFetch(accumulatorSampler, ivec3(gl_FragCoord.xy, i), 0).r;

    imageAtomicAdd(inTxPixelCounter, ivec3(gl_FragCoord.xy, i), cnt);
  }
  color = vec4(0,0,0,0);
}
)glsl";

}  // namespace QueryRenderer
