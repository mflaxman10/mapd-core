#include "GfxDriver/Pipeline/Material.h"

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/Resources/Shader.h"

namespace GfxDriver {

Material::Material(const DeviceContext& device_ctx,
                   const std::string& resource_tracking_string,
                   ShaderManager::BuilderShPtrVector& builders)
    : device_ctx_(device_ctx) {
  auto& rsrc_mgr = device_ctx_.getResourceManager();
  shader_ = rsrc_mgr.createShader(resource_tracking_string, builders);
  createLocalUniformBuffersForShader(resource_tracking_string);
}

Material::Material(const DeviceContext& device_ctx, const Material& material_to_clone)
    : device_ctx_(device_ctx) {
  auto& rsrc_mgr = device_ctx_.getResourceManager();
  auto src_shader = material_to_clone.getMaterialShader();
  shader_ = rsrc_mgr.cloneShaderFrom(src_shader);
  createLocalUniformBuffersForShader(src_shader->getTrackingData().origin);
}

Material::~Material() {
  shutdown();
}

void Material::createLocalUniformBuffersForShader(
    const std::string& resource_tracking_string) {
  auto& rsrc_mgr = device_ctx_.getResourceManager();
  auto const& lubci = shader_->getLocalUniformBufferCreationInfo();
  for (auto const& lub : lubci) {
    auto const& binding = lub.first;
    auto const& num_bytes = lub.second;
    auto buffer_resource_tracking_string =
        resource_tracking_string + " UBO(" + std::to_string(binding) + ")";
    local_uniform_buffers_[binding] =
        rsrc_mgr.createUniformBuffer(buffer_resource_tracking_string, num_bytes);
  }
}

void Material::shutdown() {
  // get resource manager
  auto& rsrc_mgr = device_ctx_.getResourceManager();

  // destroy local uniform buffers
  for (auto& local_uniform_buffer : local_uniform_buffers_) {
    auto const& buffer = local_uniform_buffer.second;
    rsrc_mgr.destroyUniformBuffer(buffer);
  }
  local_uniform_buffers_.clear();

  // destroy shader
  rsrc_mgr.destroyShader(shader_);
  shader_ = nullptr;
}

// specialization implementation of setUniformAttribute<float, 6>
template <>
void Material::setUniformAttribute<float, 6>(const std::string& attr_name,
                                             const std::array<float, 6>& attr_value) {
  auto const& ai = shader_->getUniformBlockAttrInfo(attr_name);
  // unpack mat3x2 provided as float[6] to std140 layout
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
  setUniformBlockAttribute(ai, (void*)&unpacked_attr_value[0], sizeof(float) * 12);
}

void Material::setUniformBlockAttribute(const ShaderReflection::BufferAttrInfo& ai,
                                        void* attr_value_bytes,
                                        uint32_t attr_size,
                                        uint32_t vector_index) {
  // look up the UBO by binding
  auto const& it = local_uniform_buffers_.find(ai.binding);
  CHECK(it != local_uniform_buffers_.end());
  auto const& pubo = it->second;

  // compute any vector element offset (0 for non-vectors)
  // stride has to be a multiple of 16 (per std140 rules)
  uint32_t minimum_stride = (attr_size + 15) & ~0xF;
  uint32_t vector_element_offset = (vector_index * minimum_stride);

  // validate offset and size within attr
  CHECK_LE(vector_element_offset + attr_size, static_cast<uint32_t>(ai.size));

  // compute overall offset
  uint32_t overall_offset = ai.offset + vector_element_offset;

  // validate offset and size within buffer
  CHECK_LE(overall_offset + attr_size, static_cast<uint32_t>(pubo->getNumBytes()));

  // write in the data
  pubo->updateSubData(attr_value_bytes, attr_size, overall_offset);
}

//
// facade the rest of Shader for now
//

bool Material::hasUniformAttribute(const std::string& attr_name) const {
  return shader_->hasUniformAttribute(attr_name);
}

void Material::setSamplerAttribute(const std::string& attr_name,
                                   const Texture2d* texture) {
  shader_->setSamplerAttribute(attr_name, texture);
}

void Material::setSamplerAttribute(const std::string& attr_name,
                                   const Texture2dArray* texture_array) {
  shader_->setSamplerAttribute(attr_name, texture_array);
}

void Material::setSamplerArrayAttribute(const std::string& attr_name,
                                        const std::vector<Texture2d*>& textures) {
  shader_->setSamplerArrayAttribute(attr_name, textures);
}

void Material::setSamplerArrayAttribute(
    const std::string& attr_name,
    const std::vector<Texture2dArray*>& texture_arrays) {
  shader_->setSamplerArrayAttribute(attr_name, texture_arrays);
}

void Material::setSamplerTextureImageUnit(const std::string& attr_name,
                                          const uint32_t start_tex_image_unit) {
  shader_->setSamplerTextureImageUnit(attr_name, start_tex_image_unit);
}
// TODO(croot): support mip-maps

uint32_t Material::setSamplerArrayTextureImageUnit(const std::string& attr_name,
                                                   const uint32_t start_tex_image_unit,
                                                   const int num_elems_to_set) {
  return shader_->setSamplerArrayTextureImageUnit(
      attr_name, start_tex_image_unit, num_elems_to_set);
}

void Material::setImageLoadStoreAttribute(const std::string& attr_name,
                                          const Texture2d* texture,
                                          const int layer_idx) {
  shader_->setImageLoadStoreAttribute(attr_name, texture, layer_idx);
}

void Material::setImageLoadStoreAttribute(const std::string& attr_name,
                                          const Texture2dArray* texture_array,
                                          const int layer_idx) {
  shader_->setImageLoadStoreAttribute(attr_name, texture_array, layer_idx);
}

void Material::setImageLoadStoreAttribute(const std::string& attr_name,
                                          const std::vector<Texture2d*>& textures) {
  shader_->setImageLoadStoreAttribute(attr_name, textures);
}

void Material::setImageLoadStoreImageUnit(const std::string& attr_name,
                                          const uint32_t start_img_unit) {
  shader_->setImageLoadStoreImageUnit(attr_name, start_img_unit);
}

void Material::bindShaderStorageBufferToBlock(const std::string& block_name,
                                              const Buffer* ssbo) {
  shader_->bindShaderStorageBufferToBlock(block_name, ssbo);
}

bool Material::hasVertexAttribute(const std::string& attr_name) const {
  return shader_->hasVertexAttribute(attr_name);
}

uint32_t Material::getVertexAttributeLocation(const std::string& attr_name) const {
  return shader_->getVertexAttributeLocation(attr_name);
}

void Material::bindViewport(const ViewportBindMode bind_mode) {
  const auto viewport = device_ctx_.getViewport();
  if (bind_mode == ViewportBindMode::kPosition || bind_mode == ViewportBindMode::kAll) {
    setUniformAttribute<int>("viewport.x", viewport.getXPos());
    setUniformAttribute<int>("viewport.y", viewport.getYPos());
    // @TODO(se) REMOVE THIS AS SOON AS HUMANLY POSSIBLE!
    if (hasUniformAttribute("viewport_geom.x")) {
      setUniformAttribute<int>("viewport_geom.x", viewport.getXPos());
      setUniformAttribute<int>("viewport_geom.y", viewport.getYPos());
    }
  }
  if (bind_mode == ViewportBindMode::kHeightWidth ||
      bind_mode == ViewportBindMode::kAll) {
    setUniformAttribute<int>("viewport.width", viewport.getWidth());
    setUniformAttribute<int>("viewport.height", viewport.getHeight());
    // @TODO(se) DITTO!
    if (hasUniformAttribute("viewport_geom.width")) {
      setUniformAttribute<int>("viewport_geom.width", viewport.getWidth());
      setUniformAttribute<int>("viewport_geom.height", viewport.getHeight());
    }
  }
}

}  // namespace GfxDriver
