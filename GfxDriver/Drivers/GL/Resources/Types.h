#ifndef GFXDRIVER_GL_RESOURCES_TYPES_H_
#define GFXDRIVER_GL_RESOURCES_TYPES_H_

#include <memory>
#include <string>
#include "Shared/ShapeDrawData.h"

namespace GfxDriver {
namespace GL {

class GLShader;
class GLFramebuffer;
class GLTexture2d;
class GLTexture2dArray;
class GLBaseBuffer;
class GLLayoutManagerBuffer;
class GLVertexBuffer;
class GLPixelBuffer2d;
class GLUniformBuffer;
class GLIndexBuffer;
class GLBaseIndirectDrawBuffer;
class GLIndirectDrawVertexBuffer;
class GLIndirectDrawIndexBuffer;
class GLShaderStorageBuffer;

class GLBaseBufferLayout;
using GLBufferLayoutWkPtr = std::weak_ptr<GLBaseBufferLayout>;
using GLBufferLayoutShPtr = std::shared_ptr<GLBaseBufferLayout>;

class GLInterleavedBufferLayout;
using GLInterleavedBufferLayoutShPtr = std::shared_ptr<GLInterleavedBufferLayout>;

class GLSequentialBufferLayout;
using GLSequentialBufferLayoutShPtr = std::shared_ptr<GLSequentialBufferLayout>;

class GLShaderBlockLayout;
using GLShaderBlockLayoutShPtr = std::shared_ptr<GLShaderBlockLayout>;

class GLVertexArray;

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_TYPES_H_
