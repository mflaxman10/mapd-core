#ifndef SHADER_COMPILER_TYPES_H
#define SHADER_COMPILER_TYPES_H

#include <memory>

namespace Rendering {
namespace ShaderCompiler {

class Library;
using LibraryUqPtr = std::unique_ptr<Library>;
using LibraryShPtr = std::shared_ptr<Library>;
using LibraryWkPtr = std::weak_ptr<Library>;

}  // namespace ShaderCompiler
}  // namespace Rendering

#endif  // SHADER_COMPILER_TYPES_H
