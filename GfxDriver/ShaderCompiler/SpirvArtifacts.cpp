#include "SpirvArtifacts.h"
#include "SpirvCrossUtils.h"

#include <SPIRV/disassemble.h>

#include <spirv_cross/spirv_glsl.hpp>
#include <spirv_cross/spirv_parser.hpp>

#include <glog/logging.h>

#include <pwd.h>
#include <sys/types.h>
#include <unistd.h>
#include <fstream>
#include <functional>
#include <iomanip>

namespace GfxDriver {

void write_to_file(const std::string& filename,
                   bool isBinary,
                   std::function<void(std::ostream&)> write) {
  std::ios_base::openmode mode =
      std::ios::out |
      (isBinary ? std::ios::binary : static_cast<std::ios_base::openmode>(0));
  std::fstream file(filename, mode);
  if (file.is_open()) {
    write(file);
    file.close();
  } else {
    LOG(WARNING) << "Failed to open shader artifact file \'" + filename + "\'";
  }
}

void write_spirv_artifacts(const std::string& glslString,
                           const spirv_t& spv,
                           const spirv_t& opt_spv,
                           const std::string& baseName,
                           ArtifactType artifacts) {
  struct passwd* pw = getpwuid(getuid());
  std::string pathed_name = std::string(pw->pw_dir) + "/temp/" + baseName;

  if (ArtifactType::kGlsl & artifacts) {
    std::string filename(pathed_name + ".glsl");
    write_to_file(filename, false, [&](auto& file) { file << glslString; });
  }

  if (ArtifactType::kSpvBin & artifacts) {
    // unoptimized spirv
    if (spv.size() > 0) {
      std::string filename = pathed_name + ".spv";
      write_to_file(filename, true, [&](auto& file) {
        file.write((char*)spv.data(), spv.size() * sizeof(spirv_t));
      });
    }

    // optimized spirv
    if (opt_spv.size()) {
      std::string filename = pathed_name + ".opt.spv";
      write_to_file(filename, true, [&](auto& file) {
        file.write((char*)spv.data(), spv.size() * sizeof(spirv_t));
      });
    }
  }

  if (ArtifactType::kSpvDis & artifacts) {
    // TODO(scb): write optimized spirv disassembly as well?
    std::string filename(pathed_name + ".spvdis.txt");
    write_to_file(filename, false, [&](auto& file) { spv::Disassemble(file, spv); });
  }

  if ((ArtifactType::kSpvGlsl | ArtifactType::kSpvReflect) & artifacts) {
    std::string filename(pathed_name + ".spv.glsl");

    // Use the parser interface (demonstrate separate Parser invocation,
    // CompilerGLSL can take spirv directly as well).
    spirv_cross::Parser spirv_parser(std::move(spirv_t(spv)));
    spirv_parser.parse();
    spirv_cross::CompilerGLSL glsl(spirv_parser.get_parsed_ir());

    // Cross compile back to GLSL
    if (ArtifactType::kSpvGlsl & artifacts) {
      write_to_file(filename, false, [&](auto& file) {
        spirv_cross::CompilerGLSL::Options options;
        // These happen to be the default options. Set them anyway in case
        // that changes
        options.version = 450;
        options.es = false;
        options.vulkan_semantics = false;
        glsl.set_common_options(options);
        file << glsl.compile() << std::endl;
      });
    }

    // reflection
    if (ArtifactType::kSpvReflect & artifacts) {
      filename = pathed_name + ".spv.reflection";
      write_to_file(
          filename, false, [&](auto& file) { write_spirv_reflection(file, glsl); });
    }
  }
}

}  // namespace GfxDriver
