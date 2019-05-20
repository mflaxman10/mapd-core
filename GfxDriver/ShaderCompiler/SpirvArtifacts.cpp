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

std::string get_artifact_path() {
  // TODO(scb): std::filesystem and new logging framework improvements

  auto env = getenv("OMNISCI_shader_artifact_path");
  if (env != nullptr) {
    std::string path(env);
    if (path.back() != '/') {
      path.push_back('/');
    }
    return path;
  } else {
    // try to save in ~/temp/
    struct passwd* pw = getpwuid(getuid());
    return std::string(pw->pw_dir) + "/temp/";
  }
}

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
  std::string pathed_name = get_artifact_path() + baseName;

  if ((ArtifactType::kGlsl & artifacts) && !glslString.empty()) {
    std::string filename(pathed_name + ".glsl");
    write_to_file(filename, false, [&](auto& file) { file << glslString; });
  }

  if (!spv.empty()) {
    if (ArtifactType::kSpvBin & artifacts) {
      // unoptimized spirv
      std::string filename = pathed_name + ".spv";
      write_to_file(filename, true, [&](auto& file) {
        file.write((char*)spv.data(), spv.size() * sizeof(spirv_t));
      });

      // optimized spirv
      if (!opt_spv.empty()) {
        std::string filename = pathed_name + ".opt.spv";
        write_to_file(filename, true, [&](auto& file) {
          file.write((char*)spv.data(), spv.size() * sizeof(spirv_t));
        });
      }
    }

    if (ArtifactType::kSpvDis & artifacts) {
      // unoptimized spirv
      std::string filename = pathed_name + ".spvdis";
      write_to_file(filename, false, [&](auto& file) { spv::Disassemble(file, spv); });

      // optimized spirv
      if (!opt_spv.empty()) {
        std::string filename = pathed_name + ".opt.spvdis";
        write_to_file(
            filename, false, [&](auto& file) { spv::Disassemble(file, opt_spv); });
      }
    }

    if ((ArtifactType::kSpvGlsl | ArtifactType::kSpvReflect) & artifacts) {
      std::string filename = pathed_name + ".spv.glsl";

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
}

}  // namespace GfxDriver
