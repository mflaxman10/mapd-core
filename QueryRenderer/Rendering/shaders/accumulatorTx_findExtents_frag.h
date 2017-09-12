#ifndef ACCUMULATORTX_FINDEXTENTS_H_
#define ACCUMULATORTX_FINDEXTENTS_H_

#include <string>

namespace QueryRenderer {
struct AccumulatorTx_FindExtents_frag {
  static const std::string source;
};

const std::string AccumulatorTx_FindExtents_frag::source = R"glsl(
// FRAGMENT SHADER
#version 450 core

layout(location = 0) out vec4 color;

layout(r32ui, binding=0) uniform coherent uimage2D inExtents;

// NOTE: this should only be called in the density accumulation
// case, and thus there should only be 1 counter texture
uniform usampler2D inTxPixelCounter;
uniform usampler2DArray inTxArrayPixelCounter;

subroutine uint GetAccumulatedCnt();
subroutine uniform GetAccumulatedCnt getAccumulatedCnt;
subroutine(GetAccumulatedCnt) uint getTxAccumulatedCnt() {
  return texelFetch(inTxPixelCounter, ivec2(gl_FragCoord.xy), 0).r;
}

subroutine(GetAccumulatedCnt) uint getTxArrayAccumulatedCnt() {
  return texelFetch(inTxArrayPixelCounter, ivec3(gl_FragCoord.xy, 0), 0).r;
}

void main() {
  uint cnt = getAccumulatedCnt();
  if (cnt > 0) {
    imageAtomicMin(inExtents, ivec2(0, 0), cnt);
    imageAtomicMax(inExtents, ivec2(1, 0), cnt);
    imageAtomicAdd(inExtents, ivec2(2, 0), cnt);
    imageAtomicAdd(inExtents, ivec2(3, 0), 1);
  }

  color = vec4(0,0,0,0);
}
)glsl";

}  // namespace QueryRenderer

#endif  // ACCUMULATORTX_FINDEXTENTS_H_
