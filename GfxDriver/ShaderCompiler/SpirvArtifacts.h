#ifndef GFXDRIVER_SHADER_COMPILER_SPIRV_ARTIFACTS_H_
#define GFXDRIVER_SHADER_COMPILER_SPIRV_ARTIFACTS_H_

#include "Types.h"

#include <string>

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
                           ShaderArtifactTypeBits artifacts);

ShaderArtifactTypeBits is_always_save_artifacts_enabled();
ShaderArtifactTypeBits string_to_shader_artifact_type(std::string s);
std::string get_artifact_pathname();

// returns new path string on success or empty string on failure
std::string create_artifact_subdir(const std::string& subdir);

}  // namespace GfxDriver

#endif  // GFXDRIVER_SHADER_COMPILER_SPIRV_ARTIFACTS_H_
