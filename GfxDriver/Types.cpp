#include "GfxDriver/Types.h"
#include "GfxDriver/Enums.h"

using ::GfxDriver::SamplerFilterMode;
using ::GfxDriver::SamplerWrapMode;

namespace GfxDriver {

TextureSamplerState::TextureSamplerState()
    : minFilterMode(SamplerFilterMode::kNearest)
    , magFilterMode(SamplerFilterMode::kLinear)
    , wrapModeS(SamplerWrapMode::kClampEdge)
    , wrapModeT(SamplerWrapMode::kClampEdge) {}

TextureSamplerState::TextureSamplerState(const SamplerFilterMode minFilterMode,
                                         const SamplerFilterMode magFilterMode,
                                         const SamplerWrapMode wrapModeS,
                                         const SamplerWrapMode wrapModeT)
    : minFilterMode(minFilterMode)
    , magFilterMode(magFilterMode)
    , wrapModeS(wrapModeS)
    , wrapModeT(wrapModeT) {}

bool TextureSamplerState::operator==(const TextureSamplerState& rhs) const {
  return (minFilterMode == rhs.minFilterMode && magFilterMode == rhs.magFilterMode &&
          wrapModeS == rhs.wrapModeS && wrapModeT == rhs.wrapModeT);
}

bool TextureSamplerState::operator!=(const TextureSamplerState& rhs) const {
  return !(operator==(rhs));
}

std::string to_string(const UniqueResourceId& value) {
  return std::string("Device ") + std::to_string(value.first) +
         std::string(", Resource ") + std::to_string(value.second);
}

}  // end namespace GfxDriver

std::ostream& operator<<(std::ostream& os, const GfxDriver::UniqueResourceId& value) {
  os << GfxDriver::to_string(value);
  return os;
}
