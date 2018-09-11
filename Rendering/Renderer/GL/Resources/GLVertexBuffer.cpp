#include "GLVertexBuffer.h"
#include <algorithm>
#include "../GLResourceManager.h"

using namespace gl;

namespace Rendering {
namespace GL {
namespace Resources {

GLVertexBuffer::GLVertexBuffer(const RendererWkPtr& rendererPtr,
                               BufferAccessType accessType,
                               BufferAccessFreq accessFreq)
    : GLLayoutBuffer<GLBaseBufferLayout>(rendererPtr,
                                         GLResourceType::VERTEX_BUFFER,
                                         GLBufferType::VERTEX_BUFFER,
                                         GL_ARRAY_BUFFER,
                                         GL_ARRAY_BUFFER_BINDING,
                                         accessType,
                                         accessFreq) {}

GLVertexBuffer::GLVertexBuffer(const RendererWkPtr& rendererPtr,
                               uint64_t numBytes,
                               BufferAccessType accessType,
                               BufferAccessFreq accessFreq)
    : GLVertexBuffer(rendererPtr, accessType, accessFreq) {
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
  // if there are any vertex array objects using this vbo, they
  // would all be invalidated by this call. For now, throw an error.
  // TODO(croot): instead of throwing an error, should we invalidate
  // the vao and throw an error at the point it is attempted to be used
  // again (i.e. vao->setUsable(false))?

  RUNTIME_EX_ASSERT(_validateOneVaoInUse(layoutPtr),
                    "There are existing vertex array objects that are currently making "
                    "use of the vertex buffer. "
                    "Cannot buffer a full set of new data as it would invalidate those "
                    "vaos. Delete/clear those vaos "
                    "first.");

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

bool GLVertexBuffer::_doesVaoUseThisResource(const GLVertexArrayShPtr& vao,
                                             const GLBufferLayoutShPtr& layout) {
  CHECK(vao);
  return vao->usesVbo(this, layout);
}

bool GLVertexBuffer::_doesVaoReferenceThisResource(const GLVertexArrayShPtr& vao) {
  CHECK(vao);
  return vao->hasVboReference(this);
}

void GLVertexBuffer::_setVaoDirtyFlag(GLVertexArrayShPtr& vao, const bool dirtyFlag) {
  CHECK(vao);
  vao->_setDirtyFlag(dirtyFlag);
}

}  // namespace Resources
}  // namespace GL
}  // namespace Rendering
