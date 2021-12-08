// FRAGMENT SHADER

#define NUM_SAMPLES <numSamples>

layout(location = 0) flat in uint32_t fPolygonID;

// reuse stats buffer for fragment slot allocation atomic
layout(std430) buffer PPLL_RECORD_COUNT_SSBO {
  uint64_t unused1; // total fragments
  uint64_t unused2; // non-head total fragments
  uint32_t recordCount; // max fragments
};

layout(r32ui) uniform restrict readonly uimage2D fragmentCount;

layout (<uniformBufferMemoryLayout>) uniform CAPTURE_FRAGMENTS_UBO_TYPE {
  uint32_t imageWidth;
  uint32_t headBufferSize;
};

coherent layout (std430) buffer PPLL_RECORDS_SSBO {
  uint64_t records[];
};

// "Allocate" an index to use for the next record. Reserve width*height
// records for the list head record
uint32_t allocIndex(int y) {
  return headBufferSize + atomicAdd(recordCount, 1);
}

// sample mask, polygon id, next index
#if NUM_SAMPLES == 2
#define PACK_RECORD(sm, id, ni) (((uint64_t(sm) & 0x03) << 62) | ((uint64_t(id) & 0x3FFFFFFF) << 32) | (uint64_t(ni)))
#elif NUM_SAMPLES == 4
#define PACK_RECORD(sm, id, ni) (((uint64_t(sm) & 0x0F) << 60) | ((uint64_t(id) & 0x0FFFFFFF) << 32) | (uint64_t(ni)))
#elif NUM_SAMPLES == 8
#define PACK_RECORD(sm, id, ni) (((uint64_t(sm) & 0xFF) << 56) | ((uint64_t(id) & 0x00FFFFFF) << 32) | (uint64_t(ni)))
#endif

void main(void) {
  ivec2 P = ivec2(gl_FragCoord.xy);

  uint32_t head_index = uint32_t(P.x + P.y * imageWidth);
  uint32_t fragment_count = imageLoad(fragmentCount, ivec2(gl_FragCoord.xy)).r;
  // Only grab a slot for "next" if the pixel has more than one fragment
  if (fragment_count > 1) {
    uint32_t new_index = allocIndex(P.y);

    uint64_t record = PACK_RECORD(gl_SampleMaskIn[0], fPolygonID, new_index);

    uint64_t old_head_record = atomicExchange(records[head_index], record);
    records[new_index] = old_head_record;
  } else {
    // Only 1 fragment, just use the head record
    records[head_index] = PACK_RECORD(gl_SampleMaskIn[0], fPolygonID, 0);
  }
}
