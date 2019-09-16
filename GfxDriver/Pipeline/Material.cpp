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
  auto const& ai = shader_->_getUniformBlockAttrInfo(attr_name);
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
                                        void* attrValueBytes,
                                        uint32_t attrSize,
                                        uint32_t vectorIndex) {
  // look up the UBO by binding
  const auto& it = local_uniform_buffers_.find(ai.binding);
  CHECK(it != local_uniform_buffers_.end());
  const auto& pubo = it->second;

  // validate the size
  // @TODO(se) Find out why the size sometimes doesn't match and then put this back!
  // CHECK(attrSize == (uint32_t)ai.size);

  // get offset for this parameter in this block
  uint32_t byte_offset = ai.offset;

  // adjust offset for array elements
  // stride has to be a multiple of 16
  // std140 can suck my balls
  uint32_t minimum_stride = (attrSize + 15) & ~0xF;
  byte_offset += (vectorIndex * minimum_stride);

  // validate offset
  CHECK(byte_offset + attrSize <= static_cast<uint32_t>(pubo->getNumBytes()));

  // write in the data
  pubo->updateSubData(attrValueBytes, attrSize, byte_offset);
}

//
// facade the rest of Shader for now
//

bool Material::hasUniformAttribute(const std::string& attrName) const {
  return shader_->hasUniformAttribute(attrName);
}

void Material::setSamplerAttribute(const std::string& attrName,
                                   const Texture2d* texture) {
  shader_->setSamplerAttribute(attrName, texture);
}

void Material::setSamplerAttribute(const std::string& attrName,
                                   const Texture2dArray* textureArray) {
  shader_->setSamplerAttribute(attrName, textureArray);
}

void Material::setSamplerArrayAttribute(const std::string& attrName,
                                        const std::vector<Texture2d*>& textures) {
  shader_->setSamplerArrayAttribute(attrName, textures);
}

void Material::setSamplerArrayAttribute(
    const std::string& attrName,
    const std::vector<Texture2dArray*>& textureArrays) {
  shader_->setSamplerArrayAttribute(attrName, textureArrays);
}

void Material::setSamplerTextureImageUnit(const std::string& attrName,
                                          const uint32_t startTexImageUnit) {
  shader_->setSamplerTextureImageUnit(attrName, startTexImageUnit);
}
// TODO(croot): support mip-maps

uint32_t Material::setSamplerArrayTextureImageUnit(const std::string& attrName,
                                                   const uint32_t startTexImageUnit,
                                                   const int numElemsToSet) {
  return shader_->setSamplerArrayTextureImageUnit(
      attrName, startTexImageUnit, numElemsToSet);
}

void Material::setImageLoadStoreAttribute(const std::string& attrName,
                                          const Texture2d* texture,
                                          const int layerIdx) {
  shader_->setImageLoadStoreAttribute(attrName, texture, layerIdx);
}

void Material::setImageLoadStoreAttribute(const std::string& attrName,
                                          const Texture2dArray* textureArray,
                                          const int layerIdx) {
  shader_->setImageLoadStoreAttribute(attrName, textureArray, layerIdx);
}

void Material::setImageLoadStoreAttribute(const std::string& attrName,
                                          const std::vector<Texture2d*>& textures) {
  shader_->setImageLoadStoreAttribute(attrName, textures);
}

void Material::setImageLoadStoreImageUnit(const std::string& attrName,
                                          const uint32_t startImgUnit) {
  shader_->setImageLoadStoreImageUnit(attrName, startImgUnit);
}

bool Material::hasShaderStorageBlock(const std::string& blockName) const {
  return shader_->hasShaderStorageBlock(blockName);
}

bool Material::hasShaderStorageBlockAttribute(const std::string& attrName) const {
  return shader_->hasShaderStorageBlockAttribute(attrName);
}

GL::GLShaderBlockLayoutShPtr Material::getShaderStorageBlockLayout(
    const std::string& blockName) const {
  return shader_->getShaderStorageBlockLayout(blockName);
}

void Material::bindShaderStorageBufferToBlock(const std::string& blockName,
                                              const Buffer* ssbo) {
  shader_->bindShaderStorageBufferToBlock(blockName, ssbo);
}

bool Material::hasVertexAttribute(const std::string& attrName) const {
  return shader_->hasVertexAttribute(attrName);
}

uint32_t Material::getVertexAttributeLocation(const std::string& attrName) const {
  return shader_->getVertexAttributeLocation(attrName);
}

}  // namespace GfxDriver
