#pragma once

#include <cstdint>
#include <vector>

#include <glm/vec2.hpp>

namespace QueryRenderer {

enum SymbolFlagBits {
  kNone = 0,
  kXYSymmetry = 1 << 0,
  kXSymmetry = 1 << 1,
  kCircle = 1 << 2,
  kTriangle = 1 << 3,
  kUseWindingNumberTest = 1 << 4
};

struct SymbolDefinitions {
  bool initialized = false;
  std::vector<uint32_t> flags;
  std::vector<uint32_t> segment_counts;
  std::vector<uint32_t> vert_offsets;
  std::vector<glm::vec2> verts;

  void resize(size_t size) {
    flags.resize(size);
    segment_counts.resize(size);
    vert_offsets.resize(size);
    verts.clear();
    initialized = false;
  }
};

void init_symbol_defs(SymbolDefinitions& symbol_defs);

}  // namespace QueryRenderer
