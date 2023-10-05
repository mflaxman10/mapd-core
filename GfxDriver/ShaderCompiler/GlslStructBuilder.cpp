#include "GfxDriver/ShaderCompiler/GlslStructBuilder.h"

#include <sstream>

#include "Logger/Logger.h"

namespace gfx {

std::ostream& operator<<(std::ostream& os, const GlslStructBuilder::Qualifier value) {
  using e = GlslStructBuilder::Qualifier;
  switch (value) {
    case e::kFlat:
      os << "flat";
      break;
  }
  return os;
}

GlslStructBuilder::GlslStructBuilder(const std::string& name) : name_{name} {}

void GlslStructBuilder::addMember(const std::string& name,
                                  BufferAttrType type,
                                  const std::vector<Qualifier>& qualifiers,
                                  bool is_array,
                                  int array_size) {
  auto result =
      member_map_.try_emplace(name, MemberInfo{type, qualifiers, is_array, array_size});
  CHECK(result.second) << "Duplicate struct member";
}

void GlslStructBuilder::addMember(const std::string& name,
                                  const BaseTypeGLSL& type,
                                  const std::vector<Qualifier>& qualifiers,
                                  const bool is_array,
                                  int array_size) {
  addMember(name, type.attrType(), qualifiers, is_array, array_size);
}

std::string GlslStructBuilder::createStructString() const {
  CHECK(!member_map_.empty());
  std::stringstream ss;
  ss << name_ << " {";
  for (auto const& [name, info] : member_map_) {
    ss << "\n  ";
    ss << to_string_glsl_decl(info.type) << " " << name;
    if (info.is_array) {
      ss << "[" << info.array_size << "]";
    }
    ss << ";";
  }
  ss << "\n}";
  return ss.str();
}

std::string GlslStructBuilder::createInterfaceBlockString(
    bool do_auto_locations,
    const std::set<int>& reserved_locations) const {
  CHECK(!member_map_.empty());
  std::stringstream ss;
  int location = 0;
  ss << name_ << " {";
  for (auto const& [name, info] : member_map_) {
    ss << "\n  ";
    if (do_auto_locations) {
      ss << "layout (location = " << location << ") ";
      location++;
      while (reserved_locations.count(location)) {
        location++;
      }
    }
    for (auto qualifier : info.qualifiers) {
      ss << qualifier << " ";
    }
    ss << to_string_glsl_decl(info.type) << " " << name;
    if (info.is_array) {
      ss << "[" << info.array_size << "]";
    }
    ss << ";";
  }
  ss << "\n}";
  return ss.str();
}

}  // namespace gfx
