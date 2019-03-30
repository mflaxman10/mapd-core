#ifndef GFXDRIVER_GL_RESOURCES_TYPES_H_
#define GFXDRIVER_GL_RESOURCES_TYPES_H_

#include <memory>
#include <string>
#include "Shared/ShapeDrawData.h"

namespace GfxDriver {
namespace GL {

class GLResource;
using GLResourceWkPtr = std::weak_ptr<GLResource>;
using GLResourceShPtr = std::shared_ptr<GLResource>;

struct GLTexture2dSampleProps;
class GLShader;
using GLShaderWkPtr = std::weak_ptr<GLShader>;
using GLShaderShPtr = std::shared_ptr<GLShader>;

class GLFramebuffer;
using GLFramebufferWkPtr = std::weak_ptr<GLFramebuffer>;
using GLFramebufferShPtr = std::shared_ptr<GLFramebuffer>;

class GLTexture2d;
using GLTexture2dWkPtr = std::weak_ptr<GLTexture2d>;
using GLTexture2dShPtr = std::shared_ptr<GLTexture2d>;

class GLTexture2dArray;
using GLTexture2dArrayWkPtr = std::weak_ptr<GLTexture2dArray>;
using GLTexture2dArrayShPtr = std::shared_ptr<GLTexture2dArray>;

class GLBaseBuffer;
using GLBaseBufferWkPtr = std::weak_ptr<GLBaseBuffer>;
using GLBaseBufferShPtr = std::shared_ptr<GLBaseBuffer>;

class GLLayoutManagerBuffer;
using GLLayoutManagerBufferWkPtr = std::weak_ptr<GLLayoutManagerBuffer>;
using GLLayoutManagerBufferShPtr = std::shared_ptr<GLLayoutManagerBuffer>;

class GLVertexBuffer;
using GLVertexBufferWkPtr = std::weak_ptr<GLVertexBuffer>;
using GLVertexBufferShPtr = std::shared_ptr<GLVertexBuffer>;

class GLPixelBuffer2d;
using GLPixelBuffer2dWkPtr = std::weak_ptr<GLPixelBuffer2d>;
using GLPixelBuffer2dShPtr = std::shared_ptr<GLPixelBuffer2d>;

class GLUniformBuffer;
using GLUniformBufferWkPtr = std::weak_ptr<GLUniformBuffer>;
using GLUniformBufferShPtr = std::shared_ptr<GLUniformBuffer>;

class GLIndexBuffer;
using GLIndexBufferWkPtr = std::weak_ptr<GLIndexBuffer>;
using GLIndexBufferShPtr = std::shared_ptr<GLIndexBuffer>;

class GLBaseIndirectDrawBuffer;
using GLIndirectDrawBufferWkPtr = std::weak_ptr<GLBaseIndirectDrawBuffer>;
using GLIndirectDrawBufferShPtr = std::shared_ptr<GLBaseIndirectDrawBuffer>;

class GLIndirectDrawVertexBuffer;
using GLIndirectDrawVertexBufferWkPtr = std::weak_ptr<GLIndirectDrawVertexBuffer>;
using GLIndirectDrawVertexBufferShPtr = std::shared_ptr<GLIndirectDrawVertexBuffer>;

class GLIndirectDrawIndexBuffer;
using GLIndirectDrawIndexBufferWkPtr = std::weak_ptr<GLIndirectDrawIndexBuffer>;
using GLIndirectDrawIndexBufferShPtr = std::shared_ptr<GLIndirectDrawIndexBuffer>;

class GLShaderStorageBuffer;
using GLShaderStorageBufferWkPtr = std::weak_ptr<GLShaderStorageBuffer>;
using GLShaderStorageBufferShPtr = std::shared_ptr<GLShaderStorageBuffer>;

class GLBaseBufferLayout;
using GLBufferLayoutWkPtr = std::weak_ptr<GLBaseBufferLayout>;
using GLBufferLayoutShPtr = std::shared_ptr<GLBaseBufferLayout>;

class GLCustomBufferLayout;
using GLCustomBufferLayoutShPtr = std::shared_ptr<GLCustomBufferLayout>;

class GLInterleavedBufferLayout;
using GLInterleavedBufferLayoutShPtr = std::shared_ptr<GLInterleavedBufferLayout>;

class GLSequentialBufferLayout;
using GLSequentialBufferLayoutShPtr = std::shared_ptr<GLSequentialBufferLayout>;

class GLShaderBlockLayout;
using GLShaderBlockLayoutShPtr = std::shared_ptr<GLShaderBlockLayout>;

class GLVertexArray;
using GLVertexArrayWkPtr = std::weak_ptr<GLVertexArray>;
using GLVertexArrayShPtr = std::shared_ptr<GLVertexArray>;

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_TYPES_H_
