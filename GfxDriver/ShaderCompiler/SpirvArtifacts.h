#ifndef GFXDRIVER_SHADER_COMPILER_SPIRV_ARTIFACTS_H_
#define GFXDRIVER_SHADER_COMPILER_SPIRV_ARTIFACTS_H_

#include <string>
#include "Types.h"

namespace GfxDriver {
inline constexpr bool shader_artifacts_enabled_in_build() {
#ifdef SHADER_ARTIFACTS_ENABLED
  return true;
#else
  return false;
#endif
}

void write_spirv_artifacts(const std::string& glslString,
                           const spirv_t& spv,
                           const spirv_t& opt_spv,
                           const std::string& baseName,
                           ShaderArtifactType artifacts);

ShaderArtifactType is_always_save_artifacts_enabled();
std::string get_artifact_path();

}  // namespace GfxDriver

#endif  // GFXDRIVER_SHADER_COMPILER_SPIRV_ARTIFACTS_H_
