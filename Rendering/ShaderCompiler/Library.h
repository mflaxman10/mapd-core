#ifndef RENDERING_SHADER_COMPILER_LIBRARY_H_
#define RENDERING_SHADER_COMPILER_LIBRARY_H_

#include "Types.h"

#include <string>
#include <unordered_map>

namespace Rendering {
namespace ShaderCompiler {

// TODO(scb): distinguish template strings (which we want to copy and manipulate)
// versus explicit strings like passthru shaders which we can just compile and stash

class Library {
 public:
  Library() = default;
  ~Library() = default;

  //! Clear the library
  void reset();

  //! Load all the shaders referenced in a JSON manifest. Does not clear the map.
  void addFromManifestFile(const std::string& filename, const std::string& path);

  //! Add a single shader source string and internal path key
  void add(const std::string& internal_path, const std::string& source);

  //! Check if the library contains a particular shader string
  bool contains(const std::string& internal_path) const;

  //! Retrieve a shader string given an internal library path
  const std::string& get(const std::string& internal_path) const;

  Library(const Library&) = delete;
  Library& operator=(const Library&) = delete;

 private:
  using ShaderMap = std::unordered_map<std::string, std::string>;  // name, code
  ShaderMap _map;
};

}  // namespace ShaderCompiler
}  // namespace Rendering

#endif  // RENDERING_SHADER_COMPILER_LIBRARY_H_
