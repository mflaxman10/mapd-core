#include "GfxDriver/ShaderCompiler/ShaderReflection.h"
#include "Shared/Logger.h"

namespace GfxDriver {

ShaderReflection::ShaderReflection() : use_vulkan_rules_(false) {}

void ShaderReflection::initialize(bool use_vulkan_rules) {
  clear();
  use_vulkan_rules_ = use_vulkan_rules;
}

void ShaderReflection::clear() {
  vertex_attr_locations_.clear();
  samplers_.clear();
  storage_images_.clear();
  uniform_buffers_.clear();
  shader_storage_buffers_.clear();
  uniform_buffer_attrs_.clear();
  shader_storage_buffer_attrs_.clear();
}

ShaderReflection& ShaderReflection::operator=(const ShaderReflection& rhs) {
  vertex_attr_locations_ = rhs.vertex_attr_locations_;
  samplers_ = rhs.samplers_;
  storage_images_ = rhs.storage_images_;
  uniform_buffers_ = rhs.uniform_buffers_;
  shader_storage_buffers_ = rhs.shader_storage_buffers_;
  uniform_buffer_attrs_ = rhs.uniform_buffer_attrs_;
  shader_storage_buffer_attrs_ = rhs.shader_storage_buffer_attrs_;
  use_vulkan_rules_ = rhs.use_vulkan_rules_;
  return *this;
}

void ShaderReflection::validateSet(int set) {
  CHECK((use_vulkan_rules_ && set != -1) || (!use_vulkan_rules_ && set == -1));
}

void ShaderReflection::addVertexAttr(const std::string& name,
                                     int location,
                                     int array_size) {
  vertex_attr_locations_.insert_unless_different(
      name, {-1, location, -1, array_size}, "Vertex Attr");
}

void ShaderReflection::addSampler(const std::string& name,
                                  int set,
                                  int binding,
                                  int array_size) {
  validateSet(set);
  samplers_.insert_unless_different(name, {set, binding, -1, array_size}, "Sampler");
}

void ShaderReflection::addStorageImage(const std::string& name,
                                       int set,
                                       int binding,
                                       int array_size) {
  validateSet(set);
  storage_images_.insert_unless_different(
      name, {set, binding, -1, array_size}, "Storage Image");
}

void ShaderReflection::addUniformBuffer(const std::string& name,
                                        int set,
                                        int binding,
                                        int block_size) {
  validateSet(set);
  uniform_buffers_.insert_unless_different(
      name, {set, binding, -1, block_size}, "Uniform Buffer");
}

void ShaderReflection::addShaderStorageBuffer(const std::string& name,
                                              int set,
                                              int binding,
                                              int block_size) {
  validateSet(set);
  shader_storage_buffers_.insert_unless_different(
      name, {set, binding, -1, block_size}, "Shader Storage Buffer");
}

void ShaderReflection::addUniformBufferAttr(const std::string& name,
                                            int set,
                                            int binding,
                                            int offset,
                                            int size) {
  validateSet(set);
  uniform_buffer_attrs_.insert_unless_different(
      name, {set, binding, offset, size}, "Uniform Buffer Attr");
}

void ShaderReflection::addShaderStorageBufferAttr(const std::string& name,
                                                  int set,
                                                  int binding,
                                                  int offset,
                                                  int size) {
  validateSet(set);
  shader_storage_buffer_attrs_.insert_unless_different(
      name, {set, binding, offset, size}, "Shader Storage Buffer Attr");
}

bool ShaderReflection::hasVertexAttr(const std::string& name) const {
  return vertex_attr_locations_.contains(name);
}

bool ShaderReflection::hasSampler(const std::string& name) const {
  return samplers_.contains(name);
}

bool ShaderReflection::hasStorageImage(const std::string& name) const {
  return storage_images_.contains(name);
}

bool ShaderReflection::hasUniformBuffer(const std::string& name) const {
  return uniform_buffers_.contains(name);
}

bool ShaderReflection::hasShaderStorageBuffer(const std::string& name) const {
  return shader_storage_buffers_.contains(name);
}

bool ShaderReflection::hasUniformBufferAttr(const std::string& name) const {
  return uniform_buffer_attrs_.contains(name);
}

bool ShaderReflection::hasShaderStorageBufferAttr(const std::string& name) const {
  return shader_storage_buffer_attrs_.contains(name);
}

int ShaderReflection::getVertexAttrLocation(const std::string& name) const {
  return vertex_attr_locations_.find_or_default(name).binding_or_location;
}

int ShaderReflection::getVertexAttrArraySize(const std::string& name) const {
  return vertex_attr_locations_.find_or_default(name).block_or_array_size;
}

int ShaderReflection::getSamplerSet(const std::string& name) const {
  CHECK(use_vulkan_rules_);
  return samplers_.find_or_default(name).set;
}

int ShaderReflection::getSamplerBinding(const std::string& name) const {
  return samplers_.find_or_default(name).binding_or_location;
}

int ShaderReflection::getSamplerArraySize(const std::string& name) const {
  return samplers_.find_or_default(name).block_or_array_size;
}

int ShaderReflection::getStorageImageSet(const std::string& name) const {
  CHECK(use_vulkan_rules_);
  return storage_images_.find_or_default(name).set;
}

int ShaderReflection::getStorageImageBinding(const std::string& name) const {
  return storage_images_.find_or_default(name).binding_or_location;
}

int ShaderReflection::getStorageImageArraySize(const std::string& name) const {
  return storage_images_.find_or_default(name).block_or_array_size;
}

int ShaderReflection::getUniformBufferSet(const std::string& name) const {
  CHECK(use_vulkan_rules_);
  return uniform_buffers_.find_or_default(name).set;
}

int ShaderReflection::getUniformBufferBinding(const std::string& name) const {
  return uniform_buffers_.find_or_default(name).binding_or_location;
}

int ShaderReflection::getUniformBufferBlockSize(const std::string& name) const {
  return uniform_buffers_.find_or_default(name).block_or_array_size;
}

int ShaderReflection::getShaderStorageBufferSet(const std::string& name) const {
  CHECK(use_vulkan_rules_);
  return shader_storage_buffers_.find_or_default(name).set;
}

int ShaderReflection::getShaderStorageBufferBinding(const std::string& name) const {
  return shader_storage_buffers_.find_or_default(name).binding_or_location;
}

int ShaderReflection::getShaderStorageBufferBlockSize(const std::string& name) const {
  return shader_storage_buffers_.find_or_default(name).block_or_array_size;
}

const ShaderReflection::ItemInfo& ShaderReflection::getUniformBufferAttrItemInfo(
    const std::string& name) const {
  return uniform_buffer_attrs_.find_or_default(name);
}

const ShaderReflection::ItemInfo& ShaderReflection::getShaderStorageBufferAttrItemInfo(
    const std::string& name) const {
  return shader_storage_buffer_attrs_.find_or_default(name);
}

const ShaderReflection::NameVector ShaderReflection::getAllUniformBufferNames() const {
  NameVector names;
  for (auto const& ub : uniform_buffers_.the_map()) {
    names.emplace_back(ub.first);
  }
  return names;
}

}  // namespace GfxDriver
