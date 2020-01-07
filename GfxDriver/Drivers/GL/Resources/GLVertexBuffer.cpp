#include "GfxDriver/Drivers/GL/Resources/GLVertexBuffer.h"

#include <algorithm>

#include <glbinding/gl/functions.h>

#include "GfxDriver/Drivers/GL/GLResourceManager.h"

using namespace gl;

namespace GfxDriver {
namespace GL {

GLVertexBuffer::GLVertexBuffer(const DeviceContext& deviceCtx,
                               BufferAccessType accessType,
                               BufferAccessFreq accessFreq)
    : GLLayoutBuffer(deviceCtx,
                     ResourceType::kVertexBuffer,
                     BufferType::kVertexBuffer,
                     accessType,
                     accessFreq) {}

GLVertexBuffer::GLVertexBuffer(const DeviceContext& deviceCtx,
                               uint64_t numBytes,
                               BufferAccessType accessType,
                               BufferAccessFreq accessFreq)
    : GLVertexBuffer(deviceCtx, accessType, accessFreq) {
  create(nullptr, numBytes, nullptr);
}

GLVertexBuffer::~GLVertexBuffer() {
  cleanupResource();
}

void GLVertexBuffer::makeEmpty() {
  PrimitiveAssemblyDependency::removeAllDependents();
  GLLayoutBuffer::makeEmpty();
}

void GLVertexBuffer::create(const void* data,
                            const uint64_t numBytes,
                            const BufferLayoutShPtr& layoutPtr) {
  GLLayoutBuffer::create(data, numBytes, layoutPtr);
}

void GLVertexBuffer::updateSubData(const void* data,
                                   const uint64_t numBytes,
                                   const uint64_t offsetBytes,
                                   const BufferLayoutShPtr& layoutPtr) {
  GLLayoutBuffer::updateSubData(data, numBytes, offsetBytes, layoutPtr);
  markPrimitiveAssembliesDirty();
}

void GLVertexBuffer::bindToShaderInternal(const Shader& activeShader,
                                          const BufferLayoutShPtr& layoutPtr,
                                          const std::string& attr,
                                          const std::string& shaderAttr,
                                          const uint32_t numInstancesPerAttr) {
  RUNTIME_EX_ASSERT(resource_handle_ != 0,
                    "Cannot bind vertex buffer. It has not been initialized with data.");
  auto layoutData = getLayoutManager().getBufferLayoutDataToUse(
      layoutPtr, "Cannot bind vertex buffer to shader. ");

  MAPD_CHECK_GL_ERROR(glBindBuffer(GL_ARRAY_BUFFER, resource_handle_));

  auto bind_attribute = [](GfxDriver::BaseTypeGLSL* attr_type,
                           uint32_t location,
                           uint64_t stride,
                           uint64_t offset,
                           uint32_t num_instances) {
    auto base_type = attr_type->baseType();
    switch (base_type) {
      case BufferAttrType::kDouble:
        MAPD_CHECK_GL_ERROR(gl::glVertexAttribLPointer(location,
                                                       attr_type->numComponents(),
                                                       GL_DOUBLE,
                                                       stride,
                                                       BUFFER_OFFSET(offset)));
        break;
      case BufferAttrType::kInt64:
        MAPD_CHECK_GL_ERROR(gl::glVertexAttribLPointer(location,
                                                       attr_type->numComponents(),
                                                       GL_INT64_ARB,
                                                       stride,
                                                       BUFFER_OFFSET(offset)));
        break;
      case BufferAttrType::kUint64:
        MAPD_CHECK_GL_ERROR(gl::glVertexAttribLPointer(location,
                                                       attr_type->numComponents(),
                                                       GL_UNSIGNED_INT64_ARB,
                                                       stride,
                                                       BUFFER_OFFSET(offset)));
        break;
      case BufferAttrType::kInt:
        MAPD_CHECK_GL_ERROR(glVertexAttribIPointer(
            location, attr_type->numComponents(), GL_INT, stride, BUFFER_OFFSET(offset)));
        break;
      case BufferAttrType::kUint:
        MAPD_CHECK_GL_ERROR(glVertexAttribIPointer(location,
                                                   attr_type->numComponents(),
                                                   GL_UNSIGNED_INT,
                                                   stride,
                                                   BUFFER_OFFSET(offset)));
        break;
      case BufferAttrType::kFloat:
        MAPD_CHECK_GL_ERROR(glVertexAttribPointer(location,
                                                  attr_type->numComponents(),
                                                  GL_FLOAT,
                                                  gl::GL_FALSE,
                                                  stride,
                                                  BUFFER_OFFSET(offset)));
        break;
      default:
        CHECK(false);
    }
    MAPD_CHECK_GL_ERROR(glEnableVertexAttribArray(location));
    if (num_instances) {
      MAPD_CHECK_GL_ERROR(glVertexAttribDivisor(location, num_instances));
    }
  };

  layoutData.layout->bindToShader(bind_attribute,
                                  activeShader,
                                  layoutData.used_bytes,
                                  layoutData.offset_bytes,
                                  attr,
                                  shaderAttr,
                                  numInstancesPerAttr);
}

}  // namespace GL
}  // namespace GfxDriver
