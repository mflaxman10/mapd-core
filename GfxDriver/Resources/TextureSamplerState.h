#pragma once

#include "GfxDriver/Resources/Enums.h"

namespace GfxDriver {

struct TextureSamplerState {
  SamplerFilterMode minFilterMode;
  SamplerFilterMode magFilterMode;
  SamplerWrapMode wrapModeS;
  SamplerWrapMode wrapModeT;
  // SamplerMipmapMode
  // Anisotropy

  TextureSamplerState();
  TextureSamplerState(const SamplerFilterMode minFilterMode,
                      const SamplerFilterMode magFilterMode,
                      const SamplerWrapMode wrapModeS,
                      const SamplerWrapMode wrapModeT);

  bool operator==(const TextureSamplerState& rhs) const;
  bool operator!=(const TextureSamplerState& rhs) const;
};

}  // namespace GfxDriver
