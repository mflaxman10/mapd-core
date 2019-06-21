#include "GLVertexBuffer.h"
#include <algorithm>
#include "../GLResourceManager.h"

using namespace gl;

namespace GfxDriver {
namespace GL {

GLVertexBuffer::GLVertexBuffer(const DeviceContext& deviceCtx,
                               BufferAccessType accessType,
                               BufferAccessFreq accessFreq)
    : GLLayoutBuffer<GLBaseBufferLayout>(deviceCtx,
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

void GLVertexBuffer::_makeEmpty() {
  // NOTE: be sure to clean the GLVertexArrayResource first
  GLVertexArrayResource::_cleanupResource();
  GLLayoutManagerBuffer::_makeEmpty();
}

uint32_t GLVertexBuffer::numVertices(const GLBufferLayoutShPtr& layoutPtr) const {
  return numItems(layoutPtr);
}

void GLVertexBuffer::create(void* data,
                            const uint64_t numBytes,
                            const GLBufferLayoutShPtr& layoutPtr) {
  GLLayoutBuffer<GLBaseBufferLayout>::create(data, numBytes, layoutPtr);
}

void GLVertexBuffer::updateSubData(void* data,
                                   const uint64_t numBytes,
                                   const uint64_t offsetBytes,
                                   const GLBufferLayoutShPtr& layoutPtr) {
  // invalidate any previously used vaos attached to this buffer
  _markVertexArraysDirty(nullptr);

  GLLayoutBuffer<GLBaseBufferLayout>::updateSubData(
      data, numBytes, offsetBytes, layoutPtr);
}

void GLVertexBuffer::_bindToShaderInternal(GLShader* activeShader,
                                           const GLBufferLayoutShPtr& layoutPtr,
                                           const std::string& attr,
                                           const std::string& shaderAttr,
                                           const uint32_t numInstancesPerAttr) {
  RUNTIME_EX_ASSERT(_bufferId != 0,
                    "Cannot bind vertex buffer. It has not been initialized with data.");
  auto layoutData =
      _getBufferLayoutDataToUse(layoutPtr, "Cannot bind vertex buffer to shader. ");

  MAPD_CHECK_GL_ERROR(glBindBuffer(GL_ARRAY_BUFFER, _bufferId));
  layoutData.layoutPtr->bindToShader(activeShader,
                                     layoutData.usedBytes,
                                     layoutData.offsetBytes,
                                     attr,
                                     shaderAttr,
                                     numInstancesPerAttr);
}

bool GLVertexBuffer::_doesVaoUseThisResource(const GLVertexArray* vaoPtr,
                                             const GLBufferLayoutShPtr& layout) {
  CHECK(vaoPtr);
  return vaoPtr->usesVbo(this, layout);
}

}  // namespace GL
}  // namespace GfxDriver
