#pragma once

#include <unordered_map>

#include "GfxDriver/ShaderCompiler/Types.h"

namespace GfxDriver {

class ShaderRedecorator {
 public:
  ShaderRedecorator();
  ~ShaderRedecorator();

  void initialize(bool use_vulkan_rules, const std::string& shader_name);
  void clear();

  // public for use by DefaultIoMapResolver
  // using a magic value is not ideal
  // values above 1023 will get wrapped
  constexpr static uint32_t kUninitializedDecoration = 999;

  // GL
  void redecorate(spirv_t& spirv, ShaderReflection& reflection);

  // Vulkan
  void redecorate(spirv_t& spirv, int set, ShaderReflection& reflection);

 private:
  void redecorateInternal(spirv_t& spirv, int set, ShaderReflection& reflection);

  bool use_vulkan_rules_;
  std::string shader_name_;
  uint32_t num_vertex_attr_locations_;
  uint32_t num_gl_sampler_bindings_;
  uint32_t num_gl_storage_image_bindings_;
  std::unordered_map<int, uint32_t> num_bindings_for_set_;
};

}  // namespace GfxDriver
