#ifndef SHADER_COMPILER_TYPES_H
#define SHADER_COMPILER_TYPES_H

#include <memory>

namespace GfxDriver {
namespace ShaderCompiler {

class Library;
using LibraryUqPtr = std::unique_ptr<Library>;

class Builder;
using BuilderShPtr = std::shared_ptr<Builder>;

}  // namespace ShaderCompiler
}  // namespace GfxDriver

#endif  // SHADER_COMPILER_TYPES_H
