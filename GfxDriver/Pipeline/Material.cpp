#include "GfxDriver/Pipeline/Material.h"

#include <unordered_set>

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/Resources/UniformBuffer.h"

namespace gfx {

Material::Material(const DeviceContext& device_ctx,
                   std::string_view resource_tracking_string,
                   ShaderCacheShPtrVector& shader_caches)
    : device_ctx_{device_ctx}
    , resource_tracking_string_{resource_tracking_string}
    , shader_caches_{shader_caches} {
  validateShaderCaches();
  createLocalUniformBuffers();
}

Material::Material(const DeviceContext& device_ctx, const Material& material_to_clone)
    : device_ctx_{device_ctx}
    , resource_tracking_string_{material_to_clone.resource_tracking_string_}
    , shader_caches_{material_to_clone.shader_caches_} {
  createLocalUniformBuffers();
}

Material::~Material() {
  shutdown();
}

void Material::shutdown() {
  // get resource manager
  auto& rsrc_mgr = device_ctx_.getResourceManager();

  // destroy local uniform buffers
  for (auto& local_uniform_buffer : local_uniform_buffers_) {
    rsrc_mgr.destroyBuffer(std::move(local_uniform_buffer.second));
  }
  local_uniform_buffers_.clear();

  // forget caches
  shader_caches_.clear();
}

void Material::validateShaderCaches() const {
  // Ensure there are no invalid ShaderStage combinations
  std::unordered_set<ShaderStage> stages;
  for (auto const& cache : shader_caches_) {
    stages.insert(cache->getShaderStage());
  }

  if (stages.count(ShaderStage::kVertex)) {
    RUNTIME_EX_ASSERT(stages.count(ShaderStage::kCompute) +
                              stages.count(ShaderStage::kMeshNV) +
                              stages.count(ShaderStage::kTaskNV) ==
                          0,
                      "Invalid ShaderStage combination in Material");
  }
  if (stages.count(ShaderStage::kCompute)) {
    RUNTIME_EX_ASSERT(
        stages.count(ShaderStage::kGeometry) + stages.count(ShaderStage::kFragment) +
                stages.count(ShaderStage::kTessControl) +
                stages.count(ShaderStage::kTessEval) +
                stages.count(ShaderStage::kMeshNV) + stages.count(ShaderStage::kTaskNV) ==
            0,
        "Invalid ShaderStage combination in Material");
  }
  if (stages.count(ShaderStage::kMeshNV)) {
    RUNTIME_EX_ASSERT(stages.count(ShaderStage::kGeometry) +
                              stages.count(ShaderStage::kTessControl) +
                              stages.count(ShaderStage::kTessEval) ==
                          0,
                      "Invalid ShaderStage combination in Material");
  }
}

void Material::createLocalUniformBuffers() {
  auto& rsrc_mgr = device_ctx_.getResourceManager();

  std::unordered_set<std::string> unique_names;
  std::unordered_set<int> unique_bindings;

  // for each cache
  for (auto const& cache : shader_caches_) {
    auto const& reflection = cache->getReflection();
    // get the UBO names in this reflection
    auto const uniform_buffer_names = reflection.getAllUniformBufferNames();
    for (auto const& uniform_buffer_name : uniform_buffer_names) {
      // get binding and size for this UBO by name and validate
      auto binding = reflection.getUniformBufferBinding(uniform_buffer_name);
      auto block_size = reflection.getUniformBufferBlockSize(uniform_buffer_name);
      CHECK(binding >= 0 && block_size > 0)
          << "Failed to get binding and/or size for UBO '" << uniform_buffer_name << "'";

      // ensure unique names and bindings across all reflections
      CHECK(unique_names.find(std::string(uniform_buffer_name)) == unique_names.end())
          << "Found duplicate UBO name '" << uniform_buffer_name << "'";
      CHECK(unique_bindings.find(binding) == unique_bindings.end())
          << "Found duplicate UBO binding " << binding << " for UBO '"
          << uniform_buffer_name << "'";
      unique_names.insert(std::string(uniform_buffer_name));
      unique_bindings.insert(binding);

      // round up the required size to the UBO alignment for the device
      // otherwise the UBO creation will throw a warning
      uint64_t ubo_alignment = getDeviceContext().getLimits().uniform_buffer_alignment;
      uint64_t required_buffer_size =
          (((uint64_t)block_size + ubo_alignment - 1) / ubo_alignment) * ubo_alignment;

      // create the buffer
      auto buffer_resource_tracking_string =
          resource_tracking_string_ + " UBO(" + std::to_string(binding) + ")";
      local_uniform_buffers_[binding] = rsrc_mgr.createBuffer(
          buffer_resource_tracking_string,
          BufferCreateInfo{.buffer_type = BufferType::kUniformBuffer,
                           .size = required_buffer_size,
                           .access_type = BufferAccessType::kHostVisible,
                           .access_freq = BufferAccessFreq::kDynamic});
    }
  }
}

// specialization implementation of setUniformAttribute<float, 6>
template <>
void Material::setUniformAttribute<float, 6>(std::string_view attr_name,
                                             const std::array<float, 6>& attr_value) {
  auto const& ai = getUniformBufferAttrInfo(attr_name);
  // re-express mat3x2 provided as float[6] in std140 layout form
  std::array<float, 12> unpacked_attr_value = {attr_value[0],
                                               attr_value[1],
                                               0.0f,
                                               0.0f,
                                               attr_value[2],
                                               attr_value[3],
                                               0.0f,
                                               0.0f,
                                               attr_value[4],
                                               attr_value[5],
                                               0.0f,
                                               0.0f};
  setUniformBufferAttribute(ai, (void*)&unpacked_attr_value[0], sizeof(float) * 12);
}

void Material::setUniformBufferAttribute(const ShaderReflection::ItemInfo& ai,
                                         void* attr_value_bytes,
                                         uint32_t attr_size,
                                         uint32_t vector_index) {
  // look up the UBO by binding
  auto const& it = local_uniform_buffers_.find(ai.binding_or_location);
  CHECK(it != local_uniform_buffers_.end());
  auto const& pubo = it->second;

  // compute any vector element offset (0 for non-vectors)
  // stride has to be a multiple of 16 (per std140 rules)
  uint32_t minimum_stride = (attr_size + 15) & ~0xF;
  uint32_t vector_element_offset = (vector_index * minimum_stride);

  // validate offset and size within attr
  CHECK_LE(vector_element_offset + attr_size,
           static_cast<uint32_t>(ai.block_or_array_size));

  // compute overall offset
  uint32_t overall_offset = ai.offset + vector_element_offset;

  // validate offset and size within buffer
  CHECK_LE(overall_offset + attr_size, static_cast<uint32_t>(pubo->getNumBytes()));

  // write in the data
  pubo->updateSubData(attr_value_bytes, attr_size, overall_offset);
}

void Material::setViewportAttributes(uint32_t x,
                                     uint32_t y,
                                     uint32_t width,
                                     uint32_t height) {
  setUniformAttribute<int>("viewport.x", x);
  setUniformAttribute<int>("viewport.y", y);
  setUniformAttribute<int>("viewport.width", width);
  setUniformAttribute<int>("viewport.height", height);

  if (hasUniformAttribute("viewport_geom.x")) {
    setUniformAttribute<int>("viewport_geom.x", x);
    setUniformAttribute<int>("viewport_geom.y", y);
    setUniformAttribute<int>("viewport_geom.width", width);
    setUniformAttribute<int>("viewport_geom.height", height);
  }
}

bool Material::hasUniformAttribute(std::string_view attr_name) const {
  for (auto const& cache : shader_caches_) {
    auto const& reflection = cache->getReflection();
    if (reflection.hasUniformBufferAttr(attr_name)) {
      return true;
    }
  }
  return false;
}

bool Material::hasVertexAttribute(std::string_view attr_name) const {
  for (auto const& cache : shader_caches_) {
    auto const& reflection = cache->getReflection();
    if (reflection.hasVertexAttr(attr_name)) {
      return true;
    }
  }
  return false;
}

uint32_t Material::getVertexAttributeLocation(std::string_view attr_name) const {
  for (auto const& cache : shader_caches_) {
    auto const& reflection = cache->getReflection();
    if (reflection.hasVertexAttr(attr_name)) {
      return static_cast<uint32_t>(reflection.getVertexAttrLocation(attr_name));
    }
  }
  THROW_RUNTIME_EX("Attribute '" + std::string(attr_name) +
                   "' does not exist in shader. Cannot get attribute location.");
}

const ShaderReflection::ItemInfo& Material::getUniformBufferAttrInfo(
    std::string_view uniform_buffer_name) const {
  for (auto const& cache : shader_caches_) {
    auto const& reflection = cache->getReflection();
    auto const& ai = reflection.getUniformBufferAttrItemInfo(uniform_buffer_name);
    if (ai.binding_or_location >= 0) {
      return ai;
    }
  }
  THROW_RUNTIME_EX("Failed to find Uniform Buffer AttrInfo for '" +
                   std::string(uniform_buffer_name) + "'");
}

const ShaderReflection::ItemInfo& Material::getShaderStorageBufferAttrInfo(
    std::string_view shader_storage_buffer_name) const {
  for (auto const& cache : shader_caches_) {
    auto const& reflection = cache->getReflection();
    auto const& ai =
        reflection.getShaderStorageBufferAttrItemInfo(shader_storage_buffer_name);
    if (ai.binding_or_location >= 0) {
      return ai;
    }
  }
  THROW_RUNTIME_EX("Failed to find Shader Storage Buffer AttrInfo for '" +
                   std::string(shader_storage_buffer_name) + "'");
}

std::pair<int, int> Material::getSamplerBindingAndArraySize(
    std::string_view sampler_name) const {
  for (auto const& cache : shader_caches_) {
    auto const& reflection = cache->getReflection();
    auto binding = reflection.getSamplerBinding(sampler_name);
    if (binding >= 0) {
      auto array_size = reflection.getSamplerArraySize(sampler_name);
      return {binding, array_size};
    }
  }
  THROW_RUNTIME_EX("Failed to find Sampler AttrInfo for '" + std::string(sampler_name) +
                   "'");
}

std::pair<int, int> Material::getStorageImageBindingAndArraySize(
    std::string_view storage_image_name) const {
  for (auto const& cache : shader_caches_) {
    auto const& reflection = cache->getReflection();
    auto binding = reflection.getStorageImageBinding(storage_image_name);
    if (binding >= 0) {
      auto array_size = reflection.getStorageImageArraySize(storage_image_name);
      return {binding, array_size};
    }
  }
  THROW_RUNTIME_EX("Failed to find StorageImage AttrInfo for '" +
                   std::string(storage_image_name) + "'");
}

}  // namespace gfx
