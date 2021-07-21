#if IS_OPENGL_DRIVER == 1
// In OpenGL disabling an attachment in the framebuffer causes
// the locations to shift (there's no equivalent to Vulkan's unused and preserved attachments)
layout(location = 0) out uint idA;
layout(location = 1) out uint idB;
layout(location = 2) out uint tableId;
#else
layout(location = 1) out uint idA;
layout(location = 2) out uint idB;
layout(location = 3) out uint tableId;
#endif

uniform usampler2DArray id1AArraySampler;
uniform usampler2DArray id1BArraySampler;
uniform usampler2DArray id2ArraySampler;

layout(<uniformBufferMemoryLayout>) uniform EGL_MULTI_GPU_COMPOSITE_FRAG_UBO_TYPE {
  int usedIndexRangeStart;
  int usedIndexRangeEnd;
  uint usedIndexBitmap;
  int passIdx;
};

void main() {
  uint primitiveIdA = 0;
  uint primitiveIdB = 0;
  uint primitiveTableId = 0;
  int i = usedIndexRangeStart;
  while (i <= usedIndexRangeEnd) {
    primitiveIdA = texelFetch(id1AArraySampler, ivec3(gl_FragCoord.xy, i), 0).r;
    primitiveIdB = texelFetch(id1BArraySampler, ivec3(gl_FragCoord.xy, i), 0).r;
    primitiveTableId = texelFetch(id2ArraySampler, ivec3(gl_FragCoord.xy, i), 0).r;

    if (primitiveIdA > 0 || primitiveIdB > 0) {
      break;
    }
    ++i;
  }

  if (passIdx > 0 && primitiveIdA == 0 && primitiveIdB == 0) {
    discard;
  }

  idA = primitiveIdA;
  idB = primitiveIdB;
  tableId = primitiveTableId;
}
