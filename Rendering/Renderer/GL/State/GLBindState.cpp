#include "GLBindState.h"
#include "../MapDGL.h"
#include "../Resources/GLFramebuffer.h"
#include "../Resources/GLIndexBuffer.h"
#include "../Resources/GLIndirectDrawBuffer.h"
#include "../Resources/GLPixelBuffer2d.h"
#include "../Resources/GLRenderbuffer.h"
#include "../Resources/GLResource.h"
#include "../Resources/GLShader.h"
#include "../Resources/GLShaderStorageBuffer.h"
#include "../Resources/GLTexture2d.h"
#include "../Resources/GLTexture2dArray.h"
#include "../Resources/GLUniformBuffer.h"
#include "../Resources/GLVertexArray.h"
#include "../Resources/GLVertexBuffer.h"

using namespace gl;

namespace Rendering {
namespace GL {
namespace State {

#ifndef NDEBUG
#define CHECK_IN_SYNC_GL_STATE(enumval, rsrcid)                                     \
  ([&]() {                                                                          \
    GLint currid;                                                                   \
    MAPD_CHECK_GL_ERROR(glGetIntegerv(enumval, &currid));                           \
    RUNTIME_EX_ASSERT(currid == static_cast<GLint>(rsrcid),                         \
                      "Invalid internal GL state for enum: " +                      \
                          std::to_string(static_cast<int>(enumval)) +               \
                          ". The current rsrc id is " + std::to_string(currid) +    \
                          " but was expecting it to be " + std::to_string(rsrcid) + \
                          ".");                                                     \
  }())
#else
#define CHECK_IN_SYNC_GL_STATE(enumval, rsrcid)
#endif

using Resources::BufferAccessFreq;
using Resources::BufferAccessType;

GLBindState::GLBindState(GLRenderer* prntRenderer) : _prntRenderer(prntRenderer) {}

GLBindState::~GLBindState() {}

void GLBindState::bindResource(const Resources::GLResourceShPtr& rsrc) {
  Resources::GLResourceType type = rsrc->getResourceType();
  switch (type) {
    case Resources::GLResourceType::FRAMEBUFFER:
      bindFramebuffer(std::static_pointer_cast<Resources::GLFramebuffer>(rsrc),
                      Resources::FboBind::READ_AND_DRAW);
      break;
    case Resources::GLResourceType::SHADER:
      bindShader(std::static_pointer_cast<Resources::GLShader>(rsrc));
      break;
    default:
      THROW_RUNTIME_EX("Cannot bind unsupported resource of type " +
                       Rendering::GL::Resources::to_string(type) + " to renderer.");
      break;
  }
}

void GLBindState::unbindAllTextureResources() {
  // TODO(croot): modify the bind state to handle active texture unit state, which
  // would control bound texture state instead of doing this hacky thing.
  // Right now the active texture unit is hidden away from the user, so when
  // they bind textures for any purpose, they are unaware that they may be
  // affecting the underlying state for a texture unit they don't know is
  // active. It'd be better to add an API to handle active texture unit
  // state, which would could then be used to handle sampler objects too.
  MAPD_CHECK_GL_ERROR(glBindTexture(GL_TEXTURE_2D, 0));
  MAPD_CHECK_GL_ERROR(glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, 0));
  MAPD_CHECK_GL_ERROR(glBindTexture(GL_TEXTURE_2D_ARRAY, 0));
  MAPD_CHECK_GL_ERROR(glBindTexture(GL_TEXTURE_2D_MULTISAMPLE_ARRAY, 0));
  boundTex2d.reset();
  boundTex2dArray.reset();
}

void GLBindState::bindTexture2d(const Resources::GLTexture2dShPtr& texRsrc) {
  // TODO(croot): Currently binding a texture2d will handle both multi-sampled
  // and non-multi-sampled textures. But do we want to separate the two? Is
  // there ever a case where we'd want to bind a non multi-sampled and a mult-
  // sampled texture at the same time?

  GLuint texId = 0;
  GLuint multiSampleTexId = 0;

  if (texRsrc) {
    switch (texRsrc->getTarget()) {
      case GL_TEXTURE_2D_MULTISAMPLE:
        multiSampleTexId = texRsrc->getId();
        break;
      case GL_TEXTURE_2D:
        texId = texRsrc->getId();
        break;
      default:
        CHECK(false);
    }
  }

  bool bind = (boundTex2d.owner_before(texRsrc) || texRsrc.owner_before(boundTex2d));

  if (bind) {
    if (texRsrc) {
      texRsrc->validateRenderer(__FILE__, __LINE__, _prntRenderer);
    }

    MAPD_CHECK_GL_ERROR(glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, multiSampleTexId));
    MAPD_CHECK_GL_ERROR(glBindTexture(GL_TEXTURE_2D, texId));

    boundTex2d = texRsrc;
  }

  CHECK_IN_SYNC_GL_STATE(GL_TEXTURE_BINDING_2D, texId);
  CHECK_IN_SYNC_GL_STATE(GL_TEXTURE_BINDING_2D_MULTISAMPLE, multiSampleTexId);
}

void GLBindState::bindTexture2dArray(
    const Resources::GLTexture2dArrayShPtr& texArrayRsrc) {
  // TODO(croot): Currently binding a Texture2dArray will handle both multi-sampled
  // and non-multi-sampled textures. But do we want to separate the two? Is
  // there ever a case where we'd want to bind a non multi-sampled and a mult-
  // sampled texture array at the same time?

  GLuint texId = 0;
  GLuint multiSampleTexId = 0;

  if (texArrayRsrc) {
    switch (texArrayRsrc->getTarget()) {
      case GL_TEXTURE_2D_MULTISAMPLE_ARRAY:
        multiSampleTexId = texArrayRsrc->getId();
        break;
      case GL_TEXTURE_2D_ARRAY:
        texId = texArrayRsrc->getId();
        break;
      default:
        CHECK(false);
    }
  }

  bool bind = (boundTex2dArray.owner_before(texArrayRsrc) ||
               texArrayRsrc.owner_before(boundTex2dArray));

  if (bind) {
    if (texArrayRsrc) {
      texArrayRsrc->validateRenderer(__FILE__, __LINE__, _prntRenderer);
    }

    MAPD_CHECK_GL_ERROR(glBindTexture(GL_TEXTURE_2D_MULTISAMPLE_ARRAY, multiSampleTexId));
    MAPD_CHECK_GL_ERROR(glBindTexture(GL_TEXTURE_2D_ARRAY, texId));

    boundTex2dArray = texArrayRsrc;
  }

  CHECK_IN_SYNC_GL_STATE(GL_TEXTURE_BINDING_2D_ARRAY, texId);
  CHECK_IN_SYNC_GL_STATE(GL_TEXTURE_BINDING_2D_MULTISAMPLE_ARRAY, multiSampleTexId);
}

void GLBindState::bindVertexBuffer(const Resources::GLVertexBufferShPtr& vboRsrc) {
  GLuint vboId = (vboRsrc ? vboRsrc->getId() : 0);

  bool bind = (boundVbo.owner_before(vboRsrc) || vboRsrc.owner_before(boundVbo));

  if (bind) {
    if (vboRsrc) {
      vboRsrc->validateRenderer(__FILE__, __LINE__, _prntRenderer);
    }

    MAPD_CHECK_GL_ERROR(glBindBuffer(GL_ARRAY_BUFFER, vboId));

    boundVbo = vboRsrc;
  }

  CHECK_IN_SYNC_GL_STATE(GL_ARRAY_BUFFER_BINDING, vboId);
}

void GLBindState::bindFramebuffer(const Resources::GLFramebufferShPtr& fbRsrc,
                                  Resources::FboBind bindType) {
  GLuint fboId = (fbRsrc ? fbRsrc->getId() : 0);

  bool bindRead = false;
  bool bindDraw = false;

  switch (bindType) {
    case Resources::FboBind::READ:
      bindRead = (boundReadFbo.owner_before(fbRsrc) || fbRsrc.owner_before(boundReadFbo));
      break;
    case Resources::FboBind::DRAW:
      bindDraw = (boundDrawFbo.owner_before(fbRsrc) || fbRsrc.owner_before(boundDrawFbo));
      break;
    case Resources::FboBind::READ_AND_DRAW:
      bindRead = (boundReadFbo.owner_before(fbRsrc) || fbRsrc.owner_before(boundReadFbo));
      bindDraw = (boundDrawFbo.owner_before(fbRsrc) || fbRsrc.owner_before(boundDrawFbo));
      break;
  }

  if (bindRead || bindDraw) {
    if (fbRsrc) {
      fbRsrc->validateRenderer(__FILE__, __LINE__, _prntRenderer);
    }

    MAPD_CHECK_GL_ERROR(glBindFramebuffer(static_cast<GLenum>(bindType), fboId));

    if (bindRead) {
      boundReadFbo = fbRsrc;
    }

    if (bindDraw) {
      boundDrawFbo = fbRsrc;
    }
  }

  CHECK_IN_SYNC_GL_STATE(GL_READ_FRAMEBUFFER_BINDING,
                         (boundReadFbo.expired() ? 0 : boundReadFbo.lock()->getId()));
  CHECK_IN_SYNC_GL_STATE(GL_DRAW_FRAMEBUFFER_BINDING,
                         (boundDrawFbo.expired() ? 0 : boundDrawFbo.lock()->getId()));
}

void GLBindState::bindShader(const Resources::GLShaderShPtr& shaderRsrc) {
  GLuint programId = (shaderRsrc ? shaderRsrc->getId() : 0);

  bool bind =
      (boundShader.owner_before(shaderRsrc) || shaderRsrc.owner_before(boundShader));

  if (bind) {
    if (shaderRsrc) {
      shaderRsrc->validateRenderer(__FILE__, __LINE__, _prntRenderer);
    }

    MAPD_CHECK_GL_ERROR(glUseProgram(programId));

    boundShader = shaderRsrc;
  }

  CHECK_IN_SYNC_GL_STATE(GL_CURRENT_PROGRAM, programId);
}

void GLBindState::bindVertexArray(const Resources::GLVertexArrayShPtr& vaoRsrc) {
  GLuint vao = 0;

  if (vaoRsrc) {
    vao = vaoRsrc->getId();

    // verify that the attached vbos are still valid.
    vaoRsrc->validateBuffers();
  }

  bool bind = (boundVao.owner_before(vaoRsrc) || vaoRsrc.owner_before(boundVao));

  if (bind) {
    if (vaoRsrc) {
      vaoRsrc->validateUsability(__FILE__, __LINE__, _prntRenderer);
    }

    MAPD_CHECK_GL_ERROR(glBindVertexArray(vao));

    boundVao = vaoRsrc;
  }

  CHECK_IN_SYNC_GL_STATE(GL_VERTEX_ARRAY_BINDING, vao);
}

void GLBindState::bindRenderbuffer(const Resources::GLRenderbufferShPtr& rboRsrc) {
  GLuint rbo = (rboRsrc ? rboRsrc->getId() : 0);

  bool bind = (boundRbo.owner_before(rboRsrc) || rboRsrc.owner_before(boundRbo));

  if (bind) {
    if (rboRsrc) {
      rboRsrc->validateRenderer(__FILE__, __LINE__, _prntRenderer);
    }

    MAPD_CHECK_GL_ERROR(glBindRenderbuffer(GL_RENDERBUFFER, rbo));

    boundRbo = rboRsrc;
  }

  CHECK_IN_SYNC_GL_STATE(GL_RENDERBUFFER_BINDING, rbo);
}

void GLBindState::bindReadPixelBuffer(const Resources::GLPixelBuffer2dShPtr& pboRsrc) {
  GLuint pbo = (pboRsrc ? pboRsrc->getId() : 0);

  bool bind = (boundReadPbo.owner_before(pboRsrc) || pboRsrc.owner_before(boundReadPbo));

  if (bind) {
    if (pboRsrc) {
      pboRsrc->validateRenderer(__FILE__, __LINE__, _prntRenderer);

      BufferAccessType accessType = pboRsrc->getAccessType();
      RUNTIME_EX_ASSERT(accessType == BufferAccessType::READ ||
                            accessType == BufferAccessType::READ_AND_WRITE ||
                            accessType == BufferAccessType::COPY,
                        "Cannot bind pbo resource for reading. It was not initialized "
                        "with READ/COPY access type.");
    }

    MAPD_CHECK_GL_ERROR(glBindBuffer(GL_PIXEL_UNPACK_BUFFER, pbo));

    boundReadPbo = pboRsrc;
  }

  CHECK_IN_SYNC_GL_STATE(GL_PIXEL_UNPACK_BUFFER_BINDING, pbo);
}

void GLBindState::bindWritePixelBuffer(const Resources::GLPixelBuffer2dShPtr& pboRsrc) {
  GLuint pbo = (pboRsrc ? pboRsrc->getId() : 0);

  bool bind =
      (boundWritePbo.owner_before(pboRsrc) || pboRsrc.owner_before(boundWritePbo));

  if (bind) {
    if (pboRsrc) {
      pboRsrc->validateRenderer(__FILE__, __LINE__, _prntRenderer);

      BufferAccessType accessType = pboRsrc->getAccessType();
      RUNTIME_EX_ASSERT(accessType == BufferAccessType::WRITE ||
                            accessType == BufferAccessType::READ_AND_WRITE ||
                            accessType == BufferAccessType::COPY,
                        "Cannot bind pbo resource for writing to. It was not initialized "
                        "with WRITE/COPY access type.");
    }

    MAPD_CHECK_GL_ERROR(glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo));

    boundWritePbo = pboRsrc;
  }

  CHECK_IN_SYNC_GL_STATE(GL_PIXEL_PACK_BUFFER_BINDING, pbo);
}

void GLBindState::bindUniformBuffer(const Resources::GLUniformBufferShPtr& uboRsrc) {
  GLuint ubo = (uboRsrc ? uboRsrc->getId() : 0);

  bool bind = (boundUbo.owner_before(uboRsrc) || uboRsrc.owner_before(boundUbo));

  if (bind) {
    if (uboRsrc) {
      uboRsrc->validateRenderer(__FILE__, __LINE__, _prntRenderer);
    }

    MAPD_CHECK_GL_ERROR(glBindBuffer(GL_UNIFORM_BUFFER, ubo));

    boundUbo = uboRsrc;
  }

  CHECK_IN_SYNC_GL_STATE(GL_UNIFORM_BUFFER_BINDING, ubo);
}

void GLBindState::bindIndexBuffer(const Resources::GLIndexBufferShPtr& iboRsrc) {
  GLuint ibo = (iboRsrc ? iboRsrc->getId() : 0);

  bool bind = (boundIbo.owner_before(iboRsrc) || iboRsrc.owner_before(boundIbo));

  if (bind) {
    if (iboRsrc) {
      iboRsrc->validateRenderer(__FILE__, __LINE__, _prntRenderer);
    }

    MAPD_CHECK_GL_ERROR(glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo));

    boundIbo = iboRsrc;
  }

  CHECK_IN_SYNC_GL_STATE(GL_ELEMENT_ARRAY_BUFFER_BINDING, ibo);
}

void GLBindState::bindIndirectDrawBuffer(
    const Resources::GLIndirectDrawBufferShPtr& indirectRsrc) {
  GLuint indirect = (indirectRsrc ? indirectRsrc->getId() : 0);

  bool bind = (boundIndirectBuffer.owner_before(indirectRsrc) ||
               indirectRsrc.owner_before(boundIndirectBuffer));

  if (bind) {
    if (indirectRsrc) {
      indirectRsrc->validateRenderer(__FILE__, __LINE__, _prntRenderer);
    }

    MAPD_CHECK_GL_ERROR(glBindBuffer(GL_DRAW_INDIRECT_BUFFER, indirect));

    boundIndirectBuffer = indirectRsrc;
  }

  CHECK_IN_SYNC_GL_STATE(GL_DRAW_INDIRECT_BUFFER_BINDING, indirect);
}

void GLBindState::bindShaderStorageBuffer(
    const Resources::GLShaderStorageBufferShPtr& ssboRsrc) {
  GLuint ssbo = (ssboRsrc ? ssboRsrc->getId() : 0);

  bool bind = (boundSsbo.owner_before(ssboRsrc) || ssboRsrc.owner_before(boundSsbo));

  if (bind) {
    if (ssboRsrc) {
      ssboRsrc->validateRenderer(__FILE__, __LINE__, _prntRenderer);
    }

    MAPD_CHECK_GL_ERROR(glBindBuffer(GL_SHADER_STORAGE_BUFFER, ssbo));

    boundSsbo = ssboRsrc;
  }

  CHECK_IN_SYNC_GL_STATE(GL_SHADER_STORAGE_BUFFER_BINDING, ssbo);
}

Resources::GLTexture2dShPtr GLBindState::getBoundTexture2d() const {
  return boundTex2d.lock();
}

bool GLBindState::hasBoundTexture2d() const {
  return boundTex2d.lock() != nullptr;
}

Resources::GLTexture2dArrayShPtr GLBindState::getBoundTexture2dArray() const {
  return boundTex2dArray.lock();
}

bool GLBindState::hasBoundTexture2dArray() const {
  return boundTex2dArray.lock() != nullptr;
}

Resources::GLVertexBufferShPtr GLBindState::getBoundVertexBuffer() const {
  return boundVbo.lock();
}

bool GLBindState::hasBoundVertexBuffer() const {
  return boundVbo.lock() != nullptr;
}

Resources::GLFramebufferShPtr GLBindState::getBoundFramebuffer(
    const Resources::FboBind bindType) const {
  switch (bindType) {
    case Resources::FboBind::READ:
      return boundReadFbo.lock();
    case Resources::FboBind::DRAW:
      return boundDrawFbo.lock();
    case Resources::FboBind::READ_AND_DRAW:
      if (!boundReadFbo.owner_before(boundDrawFbo) &&
          !boundDrawFbo.owner_before(boundReadFbo)) {
        return boundReadFbo.lock();
      }
      THROW_RUNTIME_EX(
          "The bound read and draw framebuffers are different. Please specify which "
          "framebuffer (READ or DRAW) you "
          "wish to accees.");
  }
  return nullptr;
}

bool GLBindState::hasBoundFramebuffer(const Resources::FboBind bindType) const {
  switch (bindType) {
    case Resources::FboBind::READ:
      return boundReadFbo.lock() != nullptr;
    case Resources::FboBind::DRAW:
      return boundDrawFbo.lock() != nullptr;
    case Resources::FboBind::READ_AND_DRAW:
      return (boundReadFbo.lock() != nullptr && boundDrawFbo.lock() != nullptr);
  }

  return false;
}

Resources::GLShaderShPtr GLBindState::getBoundShader() const {
  return boundShader.lock();
}

bool GLBindState::hasBoundShader() const {
  return boundShader.lock() != nullptr;
}

Resources::GLVertexArrayShPtr GLBindState::getBoundVertexArray() const {
  return boundVao.lock();
}

bool GLBindState::hasBoundVertexArray() const {
  return boundVao.lock() != nullptr;
}

Resources::GLRenderbufferShPtr GLBindState::getBoundRenderbuffer() const {
  return boundRbo.lock();
}

bool GLBindState::hasBoundRenderbuffer() const {
  return boundRbo.lock() != nullptr;
}

Resources::GLPixelBuffer2dShPtr GLBindState::getBoundReadPixelBuffer() const {
  return boundReadPbo.lock();
}

bool GLBindState::hasBoundReadPixelBuffer() const {
  return !boundReadPbo.expired();
}

Resources::GLPixelBuffer2dShPtr GLBindState::getBoundWritePixelBuffer() const {
  return boundWritePbo.lock();
}

bool GLBindState::hasBoundWritePixelBuffer() const {
  return !boundWritePbo.expired();
}

Resources::GLUniformBufferShPtr GLBindState::getBoundUniformBuffer() const {
  return boundUbo.lock();
}

bool GLBindState::hasBoundUniformBuffer() const {
  return !boundUbo.expired();
}

Resources::GLIndexBufferShPtr GLBindState::getBoundIndexBuffer() const {
  return boundIbo.lock();
}

bool GLBindState::hasBoundIndexBuffer() const {
  return !boundIbo.expired();
}

Resources::GLIndirectDrawBufferShPtr GLBindState::getBoundIndirectDrawBuffer() const {
  return boundIndirectBuffer.lock();
}

bool GLBindState::hasBoundIndirectDrawBuffer() const {
  return !boundIndirectBuffer.expired();
}

Resources::GLIndirectDrawVertexBufferShPtr GLBindState::getBoundIndirectDrawVertexBuffer()
    const {
  return std::static_pointer_cast<Resources::GLIndirectDrawVertexBuffer>(
      boundIndirectBuffer.lock());
}

bool GLBindState::hasBoundIndirectDrawVertexBuffer() const {
  Resources::GLIndirectDrawBufferShPtr boundBuffer = boundIndirectBuffer.lock();
  return (boundBuffer ? (boundBuffer->getResourceType() ==
                         Resources::GLResourceType::INDIRECT_DRAW_VERTEX_BUFFER)
                      : false);
}

Resources::GLIndirectDrawIndexBufferShPtr GLBindState::getBoundIndirectDrawIndexBuffer()
    const {
  return std::static_pointer_cast<Resources::GLIndirectDrawIndexBuffer>(
      boundIndirectBuffer.lock());
}

bool GLBindState::hasBoundIndirectDrawIndexBuffer() const {
  Resources::GLIndirectDrawBufferShPtr boundBuffer = boundIndirectBuffer.lock();
  return (boundBuffer ? (boundBuffer->getResourceType() ==
                         Resources::GLResourceType::INDIRECT_DRAW_INDEX_BUFFER)
                      : false);
}

Resources::GLShaderStorageBufferShPtr GLBindState::getBoundShaderStorageBuffer() const {
  return boundSsbo.lock();
}

bool GLBindState::hasBoundShaderStorageBuffer() const {
  return !boundSsbo.expired();
}

}  // namespace State
}  // namespace GL
}  // namespace Rendering
