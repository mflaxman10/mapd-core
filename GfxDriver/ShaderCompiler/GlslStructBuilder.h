#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/TypeGLSL.h"

namespace gfx {

class GlslStructBuilder {
 public:
  enum class Qualifier { kFlat };

  explicit GlslStructBuilder(const std::string& name);

  void addMember(const std::string& name,
                 BufferAttrType type,
                 const std::vector<Qualifier>& qualifiers = {},
                 bool is_array = false,
                 int array_size = 1);
  void addMember(const std::string& name,
                 const BaseTypeGLSL& type,
                 const std::vector<Qualifier>& qualifiers = {},
                 bool is_array = false,
                 int array_size = 1);

  // Create a struct string that is legal in GLSL and C++ (when using glm)
  // Ignores qualifiers
  std::string createStructString() const;

  // Create a string that can serve as a block definition in GLSL
  // Always includes qualifiers
  // do_auto_locations will add the `layout (location=N)` declaration to each member
  // and is useful for shader interface blocks (e.g. vertex to fragment)
  // reserved_locations will be skipped when do_auto_locations is enabled
  std::string createInterfaceBlockString(bool do_auto_locations,
                                         const std::set<int>& reserved_locations) const;

 private:
  struct MemberInfo {
    BufferAttrType type = BufferAttrType::kCOUNT;
    std::vector<Qualifier> qualifiers;
    bool is_array = false;
    int array_size = 1;
  };

  std::string name_;
  std::map<std::string, MemberInfo> member_map_;
};

}  // namespace gfx
