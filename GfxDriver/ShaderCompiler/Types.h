#ifndef SHADER_COMPILER_TYPES_H
#define SHADER_COMPILER_TYPES_H

#include <memory>
#include <string>
#include <vector>

namespace GfxDriver {
namespace ShaderCompiler {

using CStrVector = std::vector<const char*>;
using StrVector = std::vector<std::string>;
using Spirv = std::vector<uint32_t>;

class Library;
using LibraryUqPtr = std::unique_ptr<Library>;

class ShaderManager;
using ShaderManagerUqPtr = std::unique_ptr<ShaderManager>;

class GlslangWrapper;
using GlslangWrapperUqPtr = std::unique_ptr<GlslangWrapper>;

}  // namespace ShaderCompiler
}  // namespace GfxDriver

#endif  // SHADER_COMPILER_TYPES_H
