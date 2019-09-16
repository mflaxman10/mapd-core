#include "GLBindState.h"
#include "../MapDGL.h"
#include "../Resources/GLFramebuffer.h"
#include "../Resources/GLIndexBuffer.h"
#include "../Resources/GLIndirectDrawBuffer.h"
#include "../Resources/GLPixelBuffer2d.h"
#include "../Resources/GLShader.h"
#include "../Resources/GLShaderStorageBuffer.h"
#include "../Resources/GLTexture2d.h"
#include "../Resources/GLTexture2dArray.h"
#include "../Resources/GLUniformBuffer.h"
#include "../Resources/GLVertexArray.h"
#include "../Resources/GLVertexBuffer.h"

using namespace gl;

namespace GfxDriver {
namespace GL {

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

GLBindState::GLBindState() : boundTex2d(nullptr), boundTex2dArray(nullptr) {}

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
  boundTex2d = nullptr;
  boundTex2dArray = nullptr;
}

void GLBindState::bindTexture2d(const Texture2d* texRsrc) {
  // TODO(croot): Currently binding a texture2d will handle both multi-sampled
  // and non-multi-sampled textures. But do we want to separate the two? Is
  // there ever a case where we'd want to bind a non multi-sampled and a mult-
  // sampled texture at the same time?

  GLuint texId = 0;
  GLuint multiSampleTexId = 0;

  if (texRsrc) {
    if (texRsrc->getNumSamples() > 1) {
      multiSampleTexId = texRsrc->getResourceHandle();
    } else {
      texId = texRsrc->getResourceHandle();
    }
  }

  if (boundTex2d != texRsrc) {
    MAPD_CHECK_GL_ERROR(glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, multiSampleTexId));
    MAPD_CHECK_GL_ERROR(glBindTexture(GL_TEXTURE_2D, texId));

    boundTex2d = texRsrc;
  }

  CHECK_IN_SYNC_GL_STATE(GL_TEXTURE_BINDING_2D, texId);
  CHECK_IN_SYNC_GL_STATE(GL_TEXTURE_BINDING_2D_MULTISAMPLE, multiSampleTexId);
}

void GLBindState::bindTexture2dArray(const Texture2dArray* texArrayRsrc) {
  // TODO(croot): Currently binding a Texture2dArray will handle both multi-sampled
  // and non-multi-sampled textures. But do we want to separate the two? Is
  // there ever a case where we'd want to bind a non multi-sampled and a mult-
  // sampled texture array at the same time?

  GLuint texId = 0;
  GLuint multiSampleTexId = 0;

  if (texArrayRsrc) {
    if (texArrayRsrc->getNumSamples() > 1) {
      multiSampleTexId = texArrayRsrc->getResourceHandle();
    } else {
      texId = texArrayRsrc->getResourceHandle();
    }
  }

  if (boundTex2dArray != texArrayRsrc) {
    MAPD_CHECK_GL_ERROR(glBindTexture(GL_TEXTURE_2D_MULTISAMPLE_ARRAY, multiSampleTexId));
    MAPD_CHECK_GL_ERROR(glBindTexture(GL_TEXTURE_2D_ARRAY, texId));

    boundTex2dArray = texArrayRsrc;
  }

  CHECK_IN_SYNC_GL_STATE(GL_TEXTURE_BINDING_2D_ARRAY, texId);
  CHECK_IN_SYNC_GL_STATE(GL_TEXTURE_BINDING_2D_MULTISAMPLE_ARRAY, multiSampleTexId);
}

void GLBindState::bindVertexBuffer(const Buffer* vboRsrc) {
  CHECK(vboRsrc == nullptr || vboRsrc->getType() == BufferType::kVertexBuffer);

  GLuint vboId = (vboRsrc ? vboRsrc->getResourceHandle() : 0);

  if (boundVbo != vboRsrc) {
    MAPD_CHECK_GL_ERROR(glBindBuffer(GL_ARRAY_BUFFER, vboId));

    boundVbo = vboRsrc;
  }

  CHECK_IN_SYNC_GL_STATE(GL_ARRAY_BUFFER_BINDING, vboId);
}

void GLBindState::bindFramebuffer(const Framebuffer* fbRsrc) {
  GLuint fboId = (fbRsrc ? fbRsrc->getResourceHandle() : 0);

  if (boundFbo != fbRsrc) {
    MAPD_CHECK_GL_ERROR(glBindFramebuffer(GL_FRAMEBUFFER, fboId));

    boundFbo = fbRsrc;
  }

  CHECK_IN_SYNC_GL_STATE(GL_FRAMEBUFFER_BINDING,
                         (boundFbo ? boundFbo->getResourceHandle() : 0));
}

void GLBindState::bindShader(const Shader* shaderRsrc) {
  GLuint programId = (shaderRsrc ? shaderRsrc->getResourceHandle() : 0);

  if (boundShader != shaderRsrc) {
    MAPD_CHECK_GL_ERROR(glUseProgram(programId));
    boundShader = shaderRsrc;
  }

  CHECK_IN_SYNC_GL_STATE(GL_CURRENT_PROGRAM, programId);
}

void GLBindState::bindVertexArray(const GLVertexArray* vaoRsrc) {
  GLuint vao = 0;

  if (vaoRsrc) {
    vao = vaoRsrc->getResourceHandle();

    // verify that the attached vbos are still valid.
    // @TODO(se) FIX THIS!
    // validateBuffers() cannot be const, as it either modifies the state or throws
    // can hopefully remove it along with most if not all of the VertexArrayResource
    // mechanism
    const_cast<GLVertexArray*>(vaoRsrc)->validateBuffers();
  }

  if (boundVao != vaoRsrc) {
    if (vaoRsrc) {
      vaoRsrc->validateUsability(__FILE__, __LINE__);
    }

    MAPD_CHECK_GL_ERROR(glBindVertexArray(vao));

    boundVao = vaoRsrc;
  }

  CHECK_IN_SYNC_GL_STATE(GL_VERTEX_ARRAY_BINDING, vao);
}

void GLBindState::bindReadPixelBuffer(const Buffer* pboRsrc) {
  CHECK(pboRsrc == nullptr || pboRsrc->getType() == BufferType::kPixelBuffer);

  GLuint pbo = (pboRsrc ? pboRsrc->getResourceHandle() : 0);

  if (boundReadPbo != pboRsrc) {
    MAPD_CHECK_GL_ERROR(glBindBuffer(GL_PIXEL_UNPACK_BUFFER, pbo));

    boundReadPbo = pboRsrc;
  }

  CHECK_IN_SYNC_GL_STATE(GL_PIXEL_UNPACK_BUFFER_BINDING, pbo);
}

void GLBindState::bindWritePixelBuffer(const Buffer* pboRsrc) {
  CHECK(pboRsrc == nullptr || pboRsrc->getType() == BufferType::kPixelBuffer);

  GLuint pbo = (pboRsrc ? pboRsrc->getResourceHandle() : 0);

  if (boundWritePbo != pboRsrc) {
    MAPD_CHECK_GL_ERROR(glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo));

    boundWritePbo = pboRsrc;
  }

  CHECK_IN_SYNC_GL_STATE(GL_PIXEL_PACK_BUFFER_BINDING, pbo);
}

void GLBindState::bindUniformBuffer(const Buffer* uboRsrc) {
  CHECK(uboRsrc == nullptr || uboRsrc->getType() == BufferType::kUniformBuffer);

  GLuint ubo = (uboRsrc ? uboRsrc->getResourceHandle() : 0);

  if (boundUbo != uboRsrc) {
    MAPD_CHECK_GL_ERROR(glBindBuffer(GL_UNIFORM_BUFFER, ubo));

    boundUbo = uboRsrc;
  }

  CHECK_IN_SYNC_GL_STATE(GL_UNIFORM_BUFFER_BINDING, ubo);
}

void GLBindState::bindIndexBuffer(const Buffer* iboRsrc) {
  CHECK(iboRsrc == nullptr || iboRsrc->getType() == BufferType::kIndexBuffer);

  GLuint ibo = (iboRsrc ? iboRsrc->getResourceHandle() : 0);

  if (boundIbo != iboRsrc) {
    MAPD_CHECK_GL_ERROR(glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo));

    boundIbo = iboRsrc;
  }

  CHECK_IN_SYNC_GL_STATE(GL_ELEMENT_ARRAY_BUFFER_BINDING, ibo);
}

void GLBindState::bindIndirectDrawBuffer(const Buffer* indirectRsrc) {
  CHECK(indirectRsrc == nullptr ||
        indirectRsrc->getType() == BufferType::kIndirectDrawIndexBuffer ||
        indirectRsrc->getType() == BufferType::kIndirectDrawVertexBuffer);

  GLuint indirect = (indirectRsrc ? indirectRsrc->getResourceHandle() : 0);

  if (boundIndirectBuffer != indirectRsrc) {
    MAPD_CHECK_GL_ERROR(glBindBuffer(GL_DRAW_INDIRECT_BUFFER, indirect));

    boundIndirectBuffer = indirectRsrc;
  }

  CHECK_IN_SYNC_GL_STATE(GL_DRAW_INDIRECT_BUFFER_BINDING, indirect);
}

void GLBindState::bindShaderStorageBuffer(const Buffer* ssboRsrc) {
  CHECK(ssboRsrc == nullptr || ssboRsrc->getType() == BufferType::kShaderStorageBuffer);

  GLuint ssbo = (ssboRsrc ? ssboRsrc->getResourceHandle() : 0);

  if (boundSsbo != ssboRsrc) {
    MAPD_CHECK_GL_ERROR(glBindBuffer(GL_SHADER_STORAGE_BUFFER, ssbo));

    boundSsbo = ssboRsrc;
  }

  CHECK_IN_SYNC_GL_STATE(GL_SHADER_STORAGE_BUFFER_BINDING, ssbo);
}

const Texture2d* GLBindState::getBoundTexture2d() const {
  return boundTex2d;
}

bool GLBindState::hasBoundTexture2d() const {
  return boundTex2d != nullptr;
}

const Texture2dArray* GLBindState::getBoundTexture2dArray() const {
  return boundTex2dArray;
}

bool GLBindState::hasBoundTexture2dArray() const {
  return boundTex2dArray != nullptr;
}

const Buffer* GLBindState::getBoundVertexBuffer() const {
  return boundVbo;
}

bool GLBindState::hasBoundVertexBuffer() const {
  return boundVbo != nullptr;
}

const Framebuffer* GLBindState::getBoundFramebuffer() const {
  return boundFbo;
}

bool GLBindState::hasBoundFramebuffer() const {
  return boundFbo != nullptr;
}

const Shader* GLBindState::getBoundShader() const {
  return boundShader;
}

bool GLBindState::hasBoundShader() const {
  return boundShader != nullptr;
}

const GLVertexArray* GLBindState::getBoundVertexArray() const {
  return boundVao;
}

bool GLBindState::hasBoundVertexArray() const {
  return boundVao != nullptr;
}

const Buffer* GLBindState::getBoundReadPixelBuffer() const {
  return boundReadPbo;
}

bool GLBindState::hasBoundReadPixelBuffer() const {
  return boundReadPbo != nullptr;
}

const Buffer* GLBindState::getBoundWritePixelBuffer() const {
  return boundWritePbo;
}

bool GLBindState::hasBoundWritePixelBuffer() const {
  return boundWritePbo != nullptr;
}

const Buffer* GLBindState::getBoundUniformBuffer() const {
  return boundUbo;
}

bool GLBindState::hasBoundUniformBuffer() const {
  return boundUbo != nullptr;
}

const Buffer* GLBindState::getBoundIndexBuffer() const {
  return boundIbo;
}

bool GLBindState::hasBoundIndexBuffer() const {
  return boundIbo != nullptr;
}

const Buffer* GLBindState::getBoundIndirectDrawBuffer() const {
  return boundIndirectBuffer;
}

bool GLBindState::hasBoundIndirectDrawBuffer() const {
  return boundIndirectBuffer != nullptr;
}

const Buffer* GLBindState::getBoundIndirectDrawVertexBuffer() const {
  if (boundIndirectBuffer &&
      boundIndirectBuffer->getResourceType() == ResourceType::kIndirectDrawVertexBuffer) {
    return boundIndirectBuffer;
  }
  return nullptr;
}

bool GLBindState::hasBoundIndirectDrawVertexBuffer() const {
  if (boundIndirectBuffer &&
      boundIndirectBuffer->getResourceType() == ResourceType::kIndirectDrawVertexBuffer) {
    return true;
  }
  return false;
}

const Buffer* GLBindState::getBoundIndirectDrawIndexBuffer() const {
  if (boundIndirectBuffer &&
      boundIndirectBuffer->getResourceType() == ResourceType::kIndirectDrawIndexBuffer) {
    return boundIndirectBuffer;
  }
  return nullptr;
}

bool GLBindState::hasBoundIndirectDrawIndexBuffer() const {
  if (boundIndirectBuffer &&
      boundIndirectBuffer->getResourceType() == ResourceType::kIndirectDrawIndexBuffer) {
    return true;
  }
  return false;
}

const Buffer* GLBindState::getBoundShaderStorageBuffer() const {
  return boundSsbo;
}

bool GLBindState::hasBoundShaderStorageBuffer() const {
  return boundSsbo != nullptr;
}

}  // namespace GL
}  // namespace GfxDriver
