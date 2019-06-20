#include "SpirvArtifacts.h"
#include "SpirvCrossUtils.h"

#include <SPIRV/disassemble.h>

#include <spirv_cross/spirv_glsl.hpp>
#include <spirv_cross/spirv_parser.hpp>

#include "Shared/Logger.h"

#include <boost/algorithm/string.hpp>

#include <pwd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <fstream>
#include <functional>
#include <iomanip>

namespace GfxDriver {

constexpr char artifact_path_env_var[] = "OMNISCI_shader_artifact_path";
constexpr char always_save_artifacts_env_var[] = "OMNISCI_always_save_shader_artifacts";

// TODO(scb): std::filesystem and new logging framework improvements
std::string get_artifact_path() {
  auto env = getenv(artifact_path_env_var);
  if (env != nullptr) {
    std::string path(env);

    // check existence and make sure it's a directory
    struct stat sb;
    if (stat(path.c_str(), &sb) == 0 && S_ISDIR(sb.st_mode)) {
      if (path.back() != '/') {
        path.push_back('/');
      }
      return path;
    } else {
      if (shader_artifacts_enabled_in_build()) {
        LOG(WARNING) << "\"" << artifact_path_env_var << "\""
                     << " environment variable is set but points to an invalid location.";
      }
      path.clear();  // doesn't exist or it's a file
    }
  }
  return std::string();
}

static std::unordered_map<std::string, ShaderArtifactType> env_var_to_artifact_map = {
    {"none", ShaderArtifactType::kNone},
    {"1", ShaderArtifactType::kAll},
    {"true", ShaderArtifactType::kAll},
    {"all", ShaderArtifactType::kAll},
    {"builder", ShaderArtifactType::kBuilder},
    {"glsl", ShaderArtifactType::kGlsl},
    {"spirv", ShaderArtifactType::kSpvBin},
    {"spirv-dis", ShaderArtifactType::kSpvDis},
    {"spirv-glsl", ShaderArtifactType::kSpvGlsl},
    {"reflect", ShaderArtifactType::kSpvReflect}};

ShaderArtifactType is_always_save_artifacts_enabled() {
  auto env = getenv(always_save_artifacts_env_var);
  if (env != nullptr) {
    std::string env_str(env);
    boost::algorithm::to_lower(env_str);
    auto const itr = env_var_to_artifact_map.find(env_str);
    if (itr != env_var_to_artifact_map.end()) {
      return itr->second;
    }
  }
  return ShaderArtifactType::kNone;
}

void write_to_file(const std::string& filename,
                   bool isBinary,
                   std::function<void(std::ostream&)> write) {
  std::ios_base::openmode mode =
      std::ios::out |
      (isBinary ? std::ios::binary : static_cast<std::ios_base::openmode>(0));
  std::fstream file(filename, mode);
  if (file) {
    write(file);
  } else {
    LOG(WARNING) << "Failed to open shader artifact file \'" + filename + "\'";
  }
}

void write_spirv_artifacts(const std::string& glslString,
                           const spirv_t& spv,
                           const spirv_t& opt_spv,
                           const std::string& baseName,
                           ShaderArtifactType artifacts) {
  if (shader_artifacts_enabled_in_build()) {
    std::string path = get_artifact_path();
    if (path.empty()) {
      LOG(WARNING) << "Unable to write spir-v artifacts, path is empty";
      return;
    }

    std::string pathed_name = path + baseName;

    if ((ShaderArtifactType::kGlsl & artifacts) && !glslString.empty()) {
      std::string filename(pathed_name + ".glsl");
      write_to_file(filename, false, [&](auto& file) { file << glslString; });
    }

    if (!spv.empty()) {
      if (ShaderArtifactType::kSpvBin & artifacts) {
        // unoptimized spirv
        std::string filename = pathed_name + ".spv";
        write_to_file(filename, true, [&](auto& file) {
          for (const auto word : spv) {
            file.write((const char*)&word, 4);
          }
        });

        // optimized spirv
        if (!opt_spv.empty()) {
          std::string filename = pathed_name + ".opt.spv";
          write_to_file(filename, true, [&](auto& file) {
            for (const auto word : spv) {
              file.write((const char*)&word, 4);
            }
          });
        }
      }

      if (ShaderArtifactType::kSpvDis & artifacts) {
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

      if ((ShaderArtifactType::kSpvGlsl | ShaderArtifactType::kSpvReflect) & artifacts) {
        std::string filename = pathed_name + ".spv.glsl";

        // Use the parser interface (demonstrate separate Parser invocation,
        // CompilerGLSL can take spirv directly as well).
        spirv_cross::Parser spirv_parser(std::move(spirv_t(spv)));
        spirv_parser.parse();
        spirv_cross::CompilerGLSL glsl(spirv_parser.get_parsed_ir());

        // Cross compile back to GLSL
        if (ShaderArtifactType::kSpvGlsl & artifacts) {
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
        if (ShaderArtifactType::kSpvReflect & artifacts) {
          filename = pathed_name + ".spv.reflection";
          write_to_file(
              filename, false, [&](auto& file) { write_spirv_reflection(file, glsl); });
        }
      }
    }
  }
}

}  // namespace GfxDriver
