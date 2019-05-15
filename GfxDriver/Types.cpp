#include <GfxDriver/Enums.h>
#include <GfxDriver/Types.h>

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

}  // end namespace GfxDriver
