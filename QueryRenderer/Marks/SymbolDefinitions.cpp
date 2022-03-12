#include "QueryRenderer/Marks/SymbolDefinitions.h"

#include "Logger/Logger.h"
#include "QueryRenderer/Marks/Enums.h"

namespace QueryRenderer {

struct SymbolDef {
  uint8_t flags{0u};
  uint8_t segment_count{0u};
  std::vector<glm::vec2> vertices;
};

SymbolDef get_symbol_def(const SymbolShapeType symbol_type) {
  SymbolDef rtn = {};
  switch (symbol_type) {
    case SymbolShapeType::kCircle:
      rtn.flags = SymbolFlagBits::kCircle;
      break;
    case SymbolShapeType::kSquare:
      rtn.flags = SymbolFlagBits::kXYSymmetry;
      rtn.vertices = {
          glm::vec2(0.0f, 1.0f), glm::vec2(1.0f, 1.0f), glm::vec2(1.0f, 0.0f)};
      break;
    case SymbolShapeType::kCross:
      rtn.flags = SymbolFlagBits::kXYSymmetry | SymbolFlagBits::kUseWindingNumberTest;
      rtn.vertices = {glm::vec2(0.0f, 1.0f),
                      glm::vec2(0.3333f, 1.0f),
                      glm::vec2(0.3333f, 0.3333f),
                      glm::vec2(1.0f, 0.3333f),
                      glm::vec2(1.0f, 0.0f)};
      break;
    case SymbolShapeType::kDiamond:
      rtn.flags = SymbolFlagBits::kXYSymmetry;
      rtn.vertices = {glm::vec2(0.0f, 1.0f), glm::vec2(1.0f, 0.0f)};
      break;
    case SymbolShapeType::kHexagonHoriz:
      rtn.flags = SymbolFlagBits::kXYSymmetry;
      rtn.vertices = {
          glm::vec2(0.0f, 1.0f), glm::vec2(1.0f, 0.5f), glm::vec2(1.0f, 0.0f)};
      break;
    case SymbolShapeType::kHexagonVert:
      rtn.flags = SymbolFlagBits::kXYSymmetry;
      rtn.vertices = {
          glm::vec2(0.0f, 1.0f), glm::vec2(0.5f, 1.0f), glm::vec2(1.0f, 0.0f)};
      break;
    case SymbolShapeType::kTriangleUp:
      rtn.flags = SymbolFlagBits::kTriangle;
      rtn.vertices = {glm::vec2(0.0f, 1.0f),
                      glm::vec2(-1.0f, -1.0f),
                      glm::vec2(1.0f, -1.0f),
                      glm::vec2(0.0f, 1.0f)};
      break;
    case SymbolShapeType::kTriangleDown:
      rtn.flags = SymbolFlagBits::kTriangle;
      rtn.vertices = {glm::vec2(0.0f, -1.0f),
                      glm::vec2(-1.0f, 1.0f),
                      glm::vec2(1.0f, 1.0f),
                      glm::vec2(0.0f, -1.0f)};
      break;
    case SymbolShapeType::kTriangleLeft:
      rtn.flags = SymbolFlagBits::kTriangle;
      rtn.vertices = {glm::vec2(-1.0f, 0.0f),
                      glm::vec2(1.0f, -1.0f),
                      glm::vec2(1.0f, 1.0f),
                      glm::vec2(-1.0f, 0.0f)};
      break;
    case SymbolShapeType::kTriangleRight:
      rtn.flags = SymbolFlagBits::kTriangle;
      rtn.vertices = {glm::vec2(1.0f, 0.0f),
                      glm::vec2(-1.0f, 1.0f),
                      glm::vec2(-1.0f, -1.0f),
                      glm::vec2(1.0f, 0.0f)};
      break;
    case SymbolShapeType::kWedge:
      rtn.flags = SymbolFlagBits::kTriangle;
      rtn.vertices = {glm::vec2(0.0f, 1.0f),
                      glm::vec2(-0.25f, -1.0f),
                      glm::vec2(0.25f, -1.0f),
                      glm::vec2(0.0f, 1.0f)};
      break;
    case SymbolShapeType::kArrow:
      rtn.flags = SymbolFlagBits::kXSymmetry | SymbolFlagBits::kUseWindingNumberTest;
      rtn.vertices = {glm::vec2(0.0f, 1.0f),
                      glm::vec2(0.4f, 0.1f),
                      glm::vec2(0.15f, 0.1f),
                      glm::vec2(0.15f, -1.0f),
                      glm::vec2(0.0f, -1.0f)};
      break;
    case SymbolShapeType::kAirplane:
      rtn.flags = SymbolFlagBits::kXSymmetry | SymbolFlagBits::kUseWindingNumberTest;
      rtn.vertices = {glm::vec2(0.0f, 1.0f),
                      glm::vec2(0.06f, 0.96f),
                      glm::vec2(0.08f, 0.9f),
                      glm::vec2(0.1f, 0.8f),
                      glm::vec2(0.1f, 0.2f),
                      glm::vec2(1.0f, -0.2f),  // wing tip
                      glm::vec2(1.0f, -0.36f),
                      glm::vec2(0.1f, -0.2f),
                      glm::vec2(0.1f, -0.7f),
                      glm::vec2(0.4f, -0.9f),  // stabilizer
                      glm::vec2(0.38f, -0.98f),
                      glm::vec2(0.0f, -0.92f)};
      break;
    case SymbolShapeType::kCOUNT:
      CHECK(false);
  }
  rtn.segment_count = rtn.vertices.size() - 1;
  return rtn;
}

void init_symbol_defs(SymbolDefinitions& symbol_defs) {
  if (!symbol_defs.initialized) {
    auto num_symbol_types = static_cast<uint32_t>(SymbolShapeType::kCOUNT);
    symbol_defs.resize(num_symbol_types);
    for (uint32_t type = 0; type < num_symbol_types; ++type) {
      auto def = get_symbol_def(static_cast<SymbolShapeType>(type));
      symbol_defs.flags[type] = def.flags;
      symbol_defs.segment_counts[type] = def.segment_count;
      symbol_defs.vert_offsets[type] = symbol_defs.verts.size();
      for (auto v : def.vertices) {
        symbol_defs.verts.push_back(v);
      }
    }
    symbol_defs.initialized = true;
  }
}

}  // namespace QueryRenderer
