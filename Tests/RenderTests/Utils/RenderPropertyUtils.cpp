#include "Tests/RenderTests/Utils/RenderPropertyUtils.h"

// Write type information for a property required by the shader to the stream
void stream_property_type_info(std::ostream& os, const PropertyInfo& info) {
  auto type_str = gfx::to_string_glsl_decl(info.type);
  auto enum_str = gfx::to_string(info.type);
  if (info.is_uniform) {
    os << "#define useU" << info.name << " 1\n";
  }
  os << "#define inT" << info.name << " " << type_str << "\n";
  os << "#define inT" << info.name << "Enum " << enum_str << "\n";
  os << "#define outT" << info.name << " " << type_str << "\n";
  os << "#define outT" << info.name << "Enum " << enum_str << "\n\n";
}

// Write a vertex attribute declaration to the stream
void stream_vertex_attr_decl(std::ostream& os,
                             const std::string& name,
                             gfx::BufferAttrType type,
                             int& location) {
  os << "layout (location = " << location << ") in " << to_string_glsl_decl(type) << " "
     << name << ";\n";
  location++;
};

// Create the 3 required injectors and populate them with the contents of 'props'
RenderPropInjectors create_render_prop_injectors(const std::vector<PropertyInfo>& props,
                                                 const std::string& ubo_name) {
  std::stringstream type_info_ss;
  std::stringstream vertex_attr_ss;
  gfx::GlslStructBuilder ubo_struct_builder(ubo_name);
  int location = 0;
  for (auto const& prop : props) {
    stream_property_type_info(type_info_ss, prop);
    if (prop.is_uniform) {
      ubo_struct_builder.addMember(prop.name, prop.type);
    } else {
      stream_vertex_attr_decl(vertex_attr_ss, prop.name, prop.type, location);
    }
  }
  return {
      std::move(type_info_ss), std::move(vertex_attr_ss), std::move(ubo_struct_builder)};
};
