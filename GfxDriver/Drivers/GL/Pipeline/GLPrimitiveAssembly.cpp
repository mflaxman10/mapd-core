#include "GLPrimitiveAssembly.h"

#include "GfxDriver/Drivers/GL/OpenGLContext.h"

#define DEBUG_LOG_VAO_LIFETIME 0

namespace GfxDriver {
namespace GL {

GLPrimitiveAssembly::GLPrimitiveAssembly(
    const DeviceContext& device_ctx,
    const std::string& resource_tracking_string,
    const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
    Buffer* ibo_ptr)
    : device_ctx_(device_ctx) {
  auto& gl_rsrc_mgr = static_cast<GLResourceManager&>(
      OpenGLContext::getGLFromDevice(device_ctx_)->getResourceManager());
  CHECK(ibo_ptr == nullptr || ibo_ptr->getType() == BufferType::kIndexBuffer);
  auto gl_ibo_ptr = static_cast<GLIndexBuffer*>(ibo_ptr);
  vertex_array_ptr_ = gl_rsrc_mgr.createVertexArray(
      resource_tracking_string, vbo_layout_attr_to_shader_attr_map, gl_ibo_ptr);
#if DEBUG_LOG_VAO_LIFETIME
  LOG(INFO) << "DEBUG: GPU " << device_ctx_.getGpuId() << ": created VAO "
            << vertex_array_ptr_->getResourceHandle() << " for '"
            << resource_tracking_string << "' at " << std::hex
            << (void*)vertex_array_ptr_;
#endif
  CHECK(vertex_array_ptr_);
  // make this PA dependent on the given VBOs and IBO
  for (auto& item : vbo_layout_attr_to_shader_attr_map) {
    CHECK(item.first.first->getType() == BufferType::kVertexBuffer);
    auto gl_vertex_buffer = static_cast<GLVertexBuffer*>(item.first.first);
    addDependency(gl_vertex_buffer);
  }
  if (ibo_ptr) {
    addDependency(gl_ibo_ptr);
  }
}

GLPrimitiveAssembly::GLPrimitiveAssembly(
    const DeviceContext& device_ctx,
    const std::string& resource_tracking_string,
    const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
    const VboLayoutAttrToShaderAttrMap& instances_attr_map,
    const uint32_t num_instances_per_attr,
    Buffer* instanced_ibo_ptr)
    : device_ctx_(device_ctx) {
  auto& glResourceMgr = static_cast<GLResourceManager&>(
      OpenGLContext::getGLFromDevice(device_ctx_)->getResourceManager());
  CHECK(instanced_ibo_ptr == nullptr ||
        instanced_ibo_ptr->getType() == BufferType::kIndexBuffer);
  auto gl_instanced_ibo_ptr = static_cast<GLIndexBuffer*>(instanced_ibo_ptr);
  vertex_array_ptr_ = glResourceMgr.createInstancingVertexArray(resource_tracking_string,
                                                                instanced_attr_map,
                                                                instances_attr_map,
                                                                num_instances_per_attr,
                                                                gl_instanced_ibo_ptr);
  CHECK(vertex_array_ptr_);
  // make this PA dependent on the given VBOs and IBO
  for (auto& item : instanced_attr_map) {
    CHECK(item.first.first->getType() == BufferType::kVertexBuffer);
    auto gl_vertex_buffer = static_cast<GLVertexBuffer*>(item.first.first);
    addDependency(gl_vertex_buffer);
  }
  for (auto& item : instances_attr_map) {
    CHECK(item.first.first->getType() == BufferType::kVertexBuffer);
    auto gl_vertex_buffer = static_cast<GLVertexBuffer*>(item.first.first);
    addDependency(gl_vertex_buffer);
  }
  if (gl_instanced_ibo_ptr) {
    addDependency(gl_instanced_ibo_ptr);
  }
}

GLPrimitiveAssembly::~GLPrimitiveAssembly() {
  shutdown();
}

void GLPrimitiveAssembly::shutdown() {
  CHECK(vertex_array_ptr_);
  auto& glResourceMgr = static_cast<GLResourceManager&>(
      OpenGLContext::getGLFromDevice(device_ctx_)->getResourceManager());
#if DEBUG_LOG_VAO_LIFETIME
  LOG(INFO) << "DEBUG: GPU " << device_ctx_.getGpuId() << ": destroying VAO "
            << vertex_array_ptr_->getResourceHandle() << " for '"
            << vertex_array_ptr_->getTrackingData().origin << "' at " << std::hex
            << (void*)vertex_array_ptr_;
#endif
  glResourceMgr.destroyVertexArray(vertex_array_ptr_);
  vertex_array_ptr_ = nullptr;
}

uint32_t GLPrimitiveAssembly::numVertices() const {
  CHECK(vertex_array_ptr_);
  return vertex_array_ptr_->numVertices();
}

uint32_t GLPrimitiveAssembly::numIndices() const {
  CHECK(vertex_array_ptr_);
  return vertex_array_ptr_->numIndices();
}

uint32_t GLPrimitiveAssembly::numInstances() const {
  CHECK(vertex_array_ptr_);
  return vertex_array_ptr_->numInstances();
}

bool GLPrimitiveAssembly::isDirty() const {
  CHECK(vertex_array_ptr_);
  return vertex_array_ptr_->isDirty();
}

void GLPrimitiveAssembly::markDirty() const {
  CHECK(vertex_array_ptr_);
  return vertex_array_ptr_->setDirtyFlag();
}

void GLPrimitiveAssembly::bindGLVertexArray() {
  CHECK(vertex_array_ptr_);
  OpenGLContext::getGLFromDevice(device_ctx_)->bindVertexArray(vertex_array_ptr_);
}

}  // namespace GL
}  // namespace GfxDriver
