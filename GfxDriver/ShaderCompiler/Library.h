#ifndef GFXDRIVER_SHADER_COMPILER_LIBRARY_H_
#define GFXDRIVER_SHADER_COMPILER_LIBRARY_H_

#include "Types.h"

#include <string>
#include <unordered_map>

namespace GfxDriver {

// TODO(scb): distinguish template strings (which we want to copy and manipulate)
// versus explicit strings like passthru shaders which we can just compile and stash

class Library {
 public:
  enum TemplateType {
    kVertex,
    kFragment,
    kGeometry,
    kTessControl,
    kTessEval,
    kCompute,
    kGlsl
  };

  enum ItemPos { kName, kType, kLang, kCode };

  using LanguageType = std::string;
  using Item = std::tuple<std::string, TemplateType, LanguageType, std::string>;

  Library() = default;
  ~Library() = default;

  //! Clear the library
  void reset();

  //! Load all the shaders referenced in a JSON manifest. Does not clear the map.
  void addFromManifestFile(const std::string& filename, const std::string& path);

  //! Add a single shader source string and internal path key
  void add(const std::string& internal_path,
           const std::string& class_name,
           const std::string& language,
           const std::string& source);

  //! Check if the library contains a particular shader string
  bool contains(const std::string& internal_path) const;

  //! Retrieve a shader string given an internal library path
  const Item& get(const std::string& internal_path) const;

  Library(const Library&) = delete;
  Library& operator=(const Library&) = delete;

 private:
  using ShaderMap = std::unordered_map<std::string, Item>;
  ShaderMap _map;
};

}  // namespace GfxDriver

#endif  // GFXDRIVER_SHADER_COMPILER_LIBRARY_H_
