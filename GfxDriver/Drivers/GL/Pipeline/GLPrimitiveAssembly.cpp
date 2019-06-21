#include "GLPrimitiveAssembly.h"

#include <GfxDriver/Drivers/GL/OpenGLContext.h>

#define DEBUG_LOG_VAO_LIFETIME 0

namespace GfxDriver {
namespace GL {

GLPrimitiveAssembly::GLPrimitiveAssembly(const DeviceContext& deviceCtx)
    : _deviceCtx(deviceCtx), _vertexArray(nullptr) {}

GLPrimitiveAssembly::~GLPrimitiveAssembly() {
  shutdown();
}

void GLPrimitiveAssembly::initialize(
    const std::string& resourceTrackingString,
    const VboLayoutAttrToShaderAttrMap& vboLayoutAttrToShaderAttrMap,
    const GLIndexBufferShPtr& iboPtr) {
  CHECK(_vertexArray == nullptr);
  auto& glResourceMgr = static_cast<GLResourceManager&>(
      OpenGLContext::getGLFromDevice(_deviceCtx)->getResourceManager());
  _vertexArray = glResourceMgr.createVertexArray(
      resourceTrackingString, vboLayoutAttrToShaderAttrMap, iboPtr);
#if DEBUG_LOG_VAO_LIFETIME
  LOG(INFO) << "DEBUG: GPU " << _deviceCtx.getGpuId() << ": created VAO "
            << _vertexArray->getResourceHandle() << " for '" << resourceTrackingString
            << "' at " << std::hex << (void*)_vertexArray;
#endif
  CHECK(_vertexArray);
}

void GLPrimitiveAssembly::initialize(const std::string& resourceTrackingString,
                                     const VboLayoutAttrToShaderAttrMap& instancedAttrMap,
                                     const VboLayoutAttrToShaderAttrMap& instancesAttrMap,
                                     const uint32_t numInstancesPerAttr,
                                     const GLIndexBufferShPtr& instancedIboPtr) {
  CHECK(_vertexArray == nullptr);
  auto& glResourceMgr = static_cast<GLResourceManager&>(
      OpenGLContext::getGLFromDevice(_deviceCtx)->getResourceManager());
  _vertexArray = glResourceMgr.createInstancingVertexArray(resourceTrackingString,
                                                           instancedAttrMap,
                                                           instancesAttrMap,
                                                           numInstancesPerAttr,
                                                           instancedIboPtr);
  CHECK(_vertexArray);
}

void GLPrimitiveAssembly::shutdown() {
  CHECK(_vertexArray);
  auto& glResourceMgr = static_cast<GLResourceManager&>(
      OpenGLContext::getGLFromDevice(_deviceCtx)->getResourceManager());
#if DEBUG_LOG_VAO_LIFETIME
  LOG(INFO) << "DEBUG: GPU " << _deviceCtx.getGpuId() << ": destroying VAO "
            << _vertexArray->getResourceHandle() << " for '"
            << _vertexArray->getTrackingData().origin << "' at " << std::hex
            << (void*)_vertexArray;
#endif
  glResourceMgr.destroyVertexArray(_vertexArray);
  _vertexArray = nullptr;
}

uint32_t GLPrimitiveAssembly::numVertices() const {
  CHECK(_vertexArray);
  return _vertexArray->numVertices();
}

uint32_t GLPrimitiveAssembly::numIndices() const {
  CHECK(_vertexArray);
  return _vertexArray->numIndices();
}

uint32_t GLPrimitiveAssembly::numInstances() const {
  CHECK(_vertexArray);
  return _vertexArray->numInstances();
}

bool GLPrimitiveAssembly::isDirty() const {
  CHECK(_vertexArray);
  return _vertexArray->isDirty();
}

void GLPrimitiveAssembly::bindGLVertexArray() {
  CHECK(_vertexArray);
  OpenGLContext::getGLFromDevice(_deviceCtx)->bindVertexArray(_vertexArray);
}

}  // namespace GL
}  // namespace GfxDriver
