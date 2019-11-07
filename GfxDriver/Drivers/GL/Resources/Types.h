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

class GLVertexArray;

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_TYPES_H_
