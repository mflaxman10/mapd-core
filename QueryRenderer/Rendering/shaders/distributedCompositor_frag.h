#ifndef QUERYRENDERER_GLX_DISTRIBUTEDCOMPOSITORFRAG_H_
#define QUERYRENDERER_GLX_DISTRIBUTEDCOMPOSITORFRAG_H_

#include <string>

namespace QueryRenderer {

struct DistributedCompositor_frag {
  static const std::string source;
};

const std::string DistributedCompositor_frag::source = R"glsl(
#version 450 core

layout(location = 0) out vec4 color;
layout(location = 1) out uint idA;
layout(location = 2) out uint idB;
layout(location = 3) out int tableId;

uniform sampler2D rgbaSampler;
uniform usampler2D id1ASampler;
uniform usampler2D id1BSampler;
uniform isampler2D id2Sampler;

uniform bool useIdBSampler;

subroutine void compositeFunc();
subroutine uniform compositeFunc Compositor;
subroutine(compositeFunc) void compositeColor() {
  ivec2 coord = ivec2(gl_FragCoord.xy);
  vec4 srcColor = texelFetch(rgbaSampler, coord, 0);
  if (srcColor.a == 0.0) {
    discard;
  }
  // NOTE: the color from the rgbaSampler should be premultiplied
  color = srcColor;
  idA = texelFetch(id1ASampler, coord, 0).r;
  if (useIdBSampler) {
    idB = texelFetch(id1BSampler, coord, 0).r;
  }
  tableId = texelFetch(id2Sampler, coord, 0).r;
}

subroutine(compositeFunc) void compositeAccumulatorIds() {
  ivec2 coord = ivec2(gl_FragCoord.xy);
  uint primitiveIdA = texelFetch(id1ASampler, coord, 0).r;
  uint primitiveIdB = 0;
  if (useIdBSampler) {
    primitiveIdB = texelFetch(id1BSampler, coord, 0).r;
  }
  int primitiveTableId = texelFetch(id2Sampler, coord, 0).r;
  if (primitiveIdA == 0 && primitiveIdB == 0 && primitiveTableId == 0) {
    discard;
  }
  idA = primitiveIdA;
  idB = primitiveIdB;
  tableId = primitiveTableId;
}

void main() {
  Compositor();
}
)glsl";

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_GLX_DISTRIBUTEDCOMPOSITORFRAG_H_
