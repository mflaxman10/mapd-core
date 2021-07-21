
layout(location = 0) out vec4 color;
layout(location = 1) out uint idA;
layout(location = 2) out uint idB;
layout(location = 3) out uint tableId;

uniform sampler2DArray rgbaSamplerArray;
uniform usampler2D id1ASampler;
uniform usampler2D id1BSampler;
uniform usampler2D id2Sampler;

#define COMP_FUNC_COLOR 0
#define COMP_FUNC_ID 1

layout(<uniformBufferMemoryLayout>) uniform DISTRIBUTED_COMPOSITOR_FRAG_UBO_TYPE {
  int useIdBSampler;
  int functionSelector;
};

void compositeColor() {
  ivec2 coord = ivec2(gl_FragCoord.xy);
  vec4 srcColor = texelFetch(rgbaSamplerArray, ivec3(coord, gl_SampleID), 0);
  if (srcColor.a == 0.0) {
    discard;
  }
  // NOTE: the color from the rgbaSamplerArray should be premultiplied
  color = srcColor;
  idA = texelFetch(id1ASampler, coord, 0).r;
  if (useIdBSampler != 0) {
    idB = texelFetch(id1BSampler, coord, 0).r;
  }
  tableId = texelFetch(id2Sampler, coord, 0).r;
}

void compositeAccumulatorIds() {
  ivec2 coord = ivec2(gl_FragCoord.xy);
  uint primitiveIdA = texelFetch(id1ASampler, coord, 0).r;
  uint primitiveIdB = 0;
  if (useIdBSampler != 0) {
    primitiveIdB = texelFetch(id1BSampler, coord, 0).r;
  }
  uint primitiveTableId = texelFetch(id2Sampler, coord, 0).r;
  if (primitiveIdA == 0 && primitiveIdB == 0 && primitiveTableId == 0) {
    discard;
  }
  color = vec4(0.0);
  idA = primitiveIdA;
  idB = primitiveIdB;
  tableId = primitiveTableId;
}

void main() {
  if (functionSelector == COMP_FUNC_COLOR) {
    compositeColor();
  } else {
    compositeAccumulatorIds();
  }
}
