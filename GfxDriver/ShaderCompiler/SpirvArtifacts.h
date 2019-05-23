#ifndef GFXDRIVER_SHADER_COMPILER_SPIRV_ARTIFACTS_H_
#define GFXDRIVER_SHADER_COMPILER_SPIRV_ARTIFACTS_H_

#include <string>
#include "Types.h"

namespace GfxDriver {

enum ArtifactType {
  kNone = 0x00,
  kGlsl = 0x01,        // input glsl from builder
  kSpvBin = 0x02,      // spirv binary blob
  kSpvDis = 0x04,      // spirv disassembly
  kSpvGlsl = 0x08,     // glsl output from spirv-cross
  kSpvReflect = 0x10,  // reflection information from spir-cross
  kAll = 0xFFFF
};

void write_spirv_artifacts(const std::string& glslString,
                           const spirv_t& spv,
                           const spirv_t& opt_spv,
                           const std::string& baseName,
                           ArtifactType artifacts);

bool is_always_save_artifacts_enabled();
std::string get_artifact_path();

}  // namespace GfxDriver

#endif  // GFXDRIVER_SHADER_COMPILER_SPIRV_ARTIFACTS_H_
