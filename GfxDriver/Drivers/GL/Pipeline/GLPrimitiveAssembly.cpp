#include "GLPrimitiveAssembly.h"

#include "GfxDriver/Drivers/GL/OpenGLContext.h"

#include "GfxDriver/Resources/IndexBuffer.h"
#include "GfxDriver/Resources/VertexBuffer.h"

#define DEBUG_LOG_VAO_LIFETIME 0

namespace GfxDriver {
namespace GL {

GLPrimitiveAssembly::GLPrimitiveAssembly(
    const DeviceContext& device_ctx,
    const std::string& resource_tracking_string,
    const Material& material,
    const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
    IndexBuffer* ibo)
    : device_ctx_(device_ctx) {
  auto& gl_rsrc_mgr = static_cast<GLResourceManager&>(
      OpenGLContext::getGLFromDevice(device_ctx_)->getResourceManager());
  vertex_array_ = gl_rsrc_mgr.createVertexArray(
      resource_tracking_string, material, vbo_layout_attr_to_shader_attr_map, ibo);
#if DEBUG_LOG_VAO_LIFETIME
  LOG(INFO) << "DEBUG: GPU " << device_ctx_.getGpuId() << ": created VAO "
            << vertex_array_->getResourceHandle() << " for '" << resource_tracking_string
            << "' at " << std::hex << (void*)vertex_array_;
#endif
  CHECK(vertex_array_);
  // make this PA dependent on the given VBOs and IBO
  for (auto& item : vbo_layout_attr_to_shader_attr_map) {
    addDependency(item.first.first);
  }
  if (ibo) {
    addDependency(ibo);
  }
}

GLPrimitiveAssembly::GLPrimitiveAssembly(
    const DeviceContext& device_ctx,
    const std::string& resource_tracking_string,
    const Material& material,
    const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
    const VboLayoutAttrToShaderAttrMap& instances_attr_map,
    const uint32_t num_instances_per_attr,
    IndexBuffer* instanced_ibo)
    : device_ctx_(device_ctx) {
  auto& glResourceMgr = static_cast<GLResourceManager&>(
      OpenGLContext::getGLFromDevice(device_ctx_)->getResourceManager());
  vertex_array_ = glResourceMgr.createInstancingVertexArray(resource_tracking_string,
                                                            material,
                                                            instanced_attr_map,
                                                            instances_attr_map,
                                                            num_instances_per_attr,
                                                            instanced_ibo);
  CHECK(vertex_array_);
  // make this PA dependent on the given VBOs and IBO
  for (auto& item : instanced_attr_map) {
    addDependency(item.first.first);
  }
  for (auto& item : instances_attr_map) {
    addDependency(item.first.first);
  }
  if (instanced_ibo) {
    addDependency(instanced_ibo);
  }
}

GLPrimitiveAssembly::~GLPrimitiveAssembly() {
  shutdown();
}

void GLPrimitiveAssembly::shutdown() {
  CHECK(vertex_array_);
  auto& glResourceMgr = static_cast<GLResourceManager&>(
      OpenGLContext::getGLFromDevice(device_ctx_)->getResourceManager());
#if DEBUG_LOG_VAO_LIFETIME
  LOG(INFO) << "DEBUG: GPU " << device_ctx_.getGpuId() << ": destroying VAO "
            << vertex_array_->getResourceHandle() << " for '"
            << vertex_array_->getTrackingData().origin << "' at " << std::hex
            << (void*)vertex_array_;
#endif
  glResourceMgr.destroyVertexArray(std::move(vertex_array_));
  vertex_array_ = nullptr;
}

uint32_t GLPrimitiveAssembly::numVertices() const {
  CHECK(vertex_array_);
  return vertex_array_->numVertices();
}

uint32_t GLPrimitiveAssembly::numIndices() const {
  CHECK(vertex_array_);
  return vertex_array_->numIndices();
}

uint32_t GLPrimitiveAssembly::numInstances() const {
  CHECK(vertex_array_);
  return vertex_array_->numInstances();
}

bool GLPrimitiveAssembly::isDirty() const {
  CHECK(vertex_array_);
  return vertex_array_->isDirty();
}

void GLPrimitiveAssembly::markDirty() const {
  CHECK(vertex_array_);
  return vertex_array_->setDirtyFlag();
}

void GLPrimitiveAssembly::bindGLVertexArray() {
  CHECK(vertex_array_);
  CHECK(vertex_array_->isUsable());
  vertex_array_->validateBuffers();
  OpenGLContext::getGLFromDevice(device_ctx_)->bindVertexArray(vertex_array_.get());
}

}  // namespace GL
}  // namespace GfxDriver
