#ifndef RENDERING_SHADER_COMPILER_LIBRARY_H_
#define RENDERING_SHADER_COMPILER_LIBRARY_H_

#include <string>
#include <unordered_map>
#include "Types.h"

namespace Rendering {
namespace ShaderCompiler {

// TODO(scb): distinguish template strings (which we want to copy and manipulate)
// versus explicit strings like passthru shaders which we can just compile and stash
//
// TODO(scb): shader cache to speed startup. This will require hashing the input
// shader and possibly even higher level inputs storing the hash with the compiled shader
// blob.

class Library {
 public:
  Library() = default;
  ~Library() = default;

  // clear the library
  void reset();

  // load all the shaders referenced in a JSON manifest. Does not clear
  // the map.
  void addFromManifestFile(const std::string& filename, const std::string& path);

  // add a single shader source string and internal path key
  void add(const std::string& internal_path, const std::string& source);

  bool contains(const std::string& internal_path) const;
  const std::string& get(const std::string& internal_path) const;

 private:
  using ShaderMap = std::unordered_map<std::string, std::string>;  // name, code
  ShaderMap _map;
};

}  // namespace ShaderCompiler
}  // namespace Rendering

#endif  // RENDERING_SHADER_COMPILER_LIBRARY_H_