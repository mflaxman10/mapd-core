#include "GLVertexBuffer.h"
#include <algorithm>
#include "../GLResourceManager.h"

using namespace gl;

namespace GfxDriver {
namespace GL {

GLVertexBuffer::GLVertexBuffer(const DeviceContext& deviceCtx,
                               BufferAccessType accessType,
                               BufferAccessFreq accessFreq)
    : GLLayoutBuffer<BaseBufferLayout>(deviceCtx,
                                       ResourceType::kVertexBuffer,
                                       BufferType::kVertexBuffer,
                                       GL_ARRAY_BUFFER,
                                       GL_ARRAY_BUFFER_BINDING,
                                       accessType,
                                       accessFreq) {}

GLVertexBuffer::GLVertexBuffer(const DeviceContext& deviceCtx,
                               uint64_t numBytes,
                               BufferAccessType accessType,
                               BufferAccessFreq accessFreq)
    : GLVertexBuffer(deviceCtx, accessType, accessFreq) {
  create(nullptr, numBytes);
}

GLVertexBuffer::~GLVertexBuffer() {
  cleanupResource();
}

void GLVertexBuffer::makeEmpty() {
  PrimitiveAssemblyDependency::removeAllDependents();
  GLLayoutManagerBuffer::makeEmpty();
}

uint32_t GLVertexBuffer::numVertices(const BufferLayoutShPtr& layoutPtr) const {
  return numItems(layoutPtr);
}

void GLVertexBuffer::create(void* data,
                            const uint64_t numBytes,
                            const BufferLayoutShPtr& layoutPtr) {
  GLLayoutBuffer<BaseBufferLayout>::create(data, numBytes, layoutPtr);
}

void GLVertexBuffer::updateSubData(void* data,
                                   const uint64_t numBytes,
                                   const uint64_t offsetBytes,
                                   const BufferLayoutShPtr& layoutPtr) {
  GLLayoutBuffer<BaseBufferLayout>::updateSubData(data, numBytes, offsetBytes, layoutPtr);
  markPrimitiveAssembliesDirty();
}

void GLVertexBuffer::_bindToShaderInternal(const Shader& activeShader,
                                           const BufferLayoutShPtr& layoutPtr,
                                           const std::string& attr,
                                           const std::string& shaderAttr,
                                           const uint32_t numInstancesPerAttr) {
  RUNTIME_EX_ASSERT(resource_handle_ != 0,
                    "Cannot bind vertex buffer. It has not been initialized with data.");
  auto layoutData =
      _getBufferLayoutDataToUse(layoutPtr, "Cannot bind vertex buffer to shader. ");

  MAPD_CHECK_GL_ERROR(glBindBuffer(GL_ARRAY_BUFFER, resource_handle_));

  auto bind_attribute = [](GfxDriver::GL::BaseTypeGL* attr,
                           uint32_t location,
                           uint64_t stride,
                           uint64_t offset,
                           uint32_t num_instances) {
    attr->bind(location, stride, offset);
    if (num_instances) {
      MAPD_CHECK_GL_ERROR(glVertexAttribDivisor(location, num_instances));
    }
  };

  layoutData.layoutPtr->bindToShader(bind_attribute,
                                     activeShader,
                                     layoutData.usedBytes,
                                     layoutData.offsetBytes,
                                     attr,
                                     shaderAttr,
                                     numInstancesPerAttr);
}

}  // namespace GL
}  // namespace GfxDriver
