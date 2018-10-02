#include <glbinding-aux/types_to_string.h>

#include "GLShaderAttrInfo.h"

#include "../GLResourceManager.h"
#include "../MapDGL.h"

using namespace gl;

namespace GfxDriver {
namespace GL {

struct Uniform1uiAttr : UniformAttrInfo {
  Uniform1uiAttr(const GLenum t, const GLint s, const GLuint l)
      : UniformAttrInfo(t, s, l) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize <= size);
    MAPD_CHECK_GL_ERROR(
        glUniform1uiv(location, attrSize, static_cast<const GLuint*>(data)));
  }
};

struct Uniform2uiAttr : UniformAttrInfo {
  Uniform2uiAttr(const GLenum t, const GLint s, const GLuint l)
      : UniformAttrInfo(t, s, l) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize <= size);
    MAPD_CHECK_GL_ERROR(
        glUniform2uiv(location, attrSize, static_cast<const GLuint*>(data)));
  }
};

struct Uniform3uiAttr : UniformAttrInfo {
  Uniform3uiAttr(const GLenum t, const GLint s, const GLuint l)
      : UniformAttrInfo(t, s, l) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize <= size);
    MAPD_CHECK_GL_ERROR(
        glUniform3uiv(location, attrSize, static_cast<const GLuint*>(data)));
  }
};

struct Uniform4uiAttr : UniformAttrInfo {
  Uniform4uiAttr(const GLenum t, const GLint s, const GLuint l)
      : UniformAttrInfo(t, s, l) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize <= size);
    MAPD_CHECK_GL_ERROR(
        glUniform4uiv(location, attrSize, static_cast<const GLuint*>(data)));
  }
};

struct Uniform1iAttr : UniformAttrInfo {
  Uniform1iAttr(const GLenum t, const GLint s, const GLuint l)
      : UniformAttrInfo(t, s, l) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize <= size);
    MAPD_CHECK_GL_ERROR(
        glUniform1iv(location, attrSize, static_cast<const GLint*>(data)));
  }
};

struct Uniform2iAttr : UniformAttrInfo {
  Uniform2iAttr(const GLenum t, const GLint s, const GLuint l)
      : UniformAttrInfo(t, s, l) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize <= size);
    MAPD_CHECK_GL_ERROR(
        glUniform2iv(location, attrSize, static_cast<const GLint*>(data)));
  }
};

struct Uniform3iAttr : UniformAttrInfo {
  Uniform3iAttr(const GLenum t, const GLint s, const GLuint l)
      : UniformAttrInfo(t, s, l) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize <= size);
    MAPD_CHECK_GL_ERROR(
        glUniform3iv(location, attrSize, static_cast<const GLint*>(data)));
  }
};

struct Uniform4iAttr : UniformAttrInfo {
  Uniform4iAttr(const GLenum t, const GLint s, const GLuint l)
      : UniformAttrInfo(t, s, l) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize <= size);
    MAPD_CHECK_GL_ERROR(
        glUniform4iv(location, attrSize, static_cast<const GLint*>(data)));
  }
};

struct Uniform1ui64Attr : UniformAttrInfo {
  Uniform1ui64Attr(const GLenum t, const GLint s, const GLuint l)
      : UniformAttrInfo(t, s, l) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize <= size);
    MAPD_CHECK_GL_ERROR(
        glUniform1ui64vNV(location, attrSize, static_cast<const GLuint64EXT*>(data)));
  }
};

struct Uniform2ui64Attr : UniformAttrInfo {
  Uniform2ui64Attr(const GLenum t, const GLint s, const GLuint l)
      : UniformAttrInfo(t, s, l) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize <= size);
    MAPD_CHECK_GL_ERROR(
        glUniform2ui64vNV(location, attrSize, static_cast<const GLuint64EXT*>(data)));
  }
};

struct Uniform3ui64Attr : UniformAttrInfo {
  Uniform3ui64Attr(const GLenum t, const GLint s, const GLuint l)
      : UniformAttrInfo(t, s, l) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize <= size);
    MAPD_CHECK_GL_ERROR(
        glUniform3ui64vNV(location, attrSize, static_cast<const GLuint64EXT*>(data)));
  }
};

struct Uniform4ui64Attr : UniformAttrInfo {
  Uniform4ui64Attr(const GLenum t, const GLint s, const GLuint l)
      : UniformAttrInfo(t, s, l) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize <= size);
    MAPD_CHECK_GL_ERROR(
        glUniform4ui64vNV(location, attrSize, static_cast<const GLuint64EXT*>(data)));
  }
};

struct Uniform1i64Attr : UniformAttrInfo {
  Uniform1i64Attr(const GLenum t, const GLint s, const GLuint l)
      : UniformAttrInfo(t, s, l) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize <= size);
    MAPD_CHECK_GL_ERROR(
        glUniform1i64vNV(location, attrSize, static_cast<const GLint64EXT*>(data)));
  }
};

struct Uniform2i64Attr : UniformAttrInfo {
  Uniform2i64Attr(const GLenum t, const GLint s, const GLuint l)
      : UniformAttrInfo(t, s, l) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize <= size);
    MAPD_CHECK_GL_ERROR(
        glUniform2i64vNV(location, attrSize, static_cast<const GLint64EXT*>(data)));
  }
};

struct Uniform3i64Attr : UniformAttrInfo {
  Uniform3i64Attr(const GLenum t, const GLint s, const GLuint l)
      : UniformAttrInfo(t, s, l) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize <= size);
    MAPD_CHECK_GL_ERROR(
        glUniform3i64vNV(location, attrSize, static_cast<const GLint64EXT*>(data)));
  }
};

struct Uniform4i64Attr : UniformAttrInfo {
  Uniform4i64Attr(const GLenum t, const GLint s, const GLuint l)
      : UniformAttrInfo(t, s, l) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize <= size);
    MAPD_CHECK_GL_ERROR(
        glUniform4i64vNV(location, attrSize, static_cast<const GLint64EXT*>(data)));
  }
};

struct Uniform1fAttr : UniformAttrInfo {
  Uniform1fAttr(const GLenum t, const GLint s, const GLuint l)
      : UniformAttrInfo(t, s, l) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize <= size);
    MAPD_CHECK_GL_ERROR(
        glUniform1fv(location, attrSize, static_cast<const GLfloat*>(data)));
  }
};

struct Uniform2fAttr : UniformAttrInfo {
  Uniform2fAttr(const GLenum t, const GLint s, const GLuint l)
      : UniformAttrInfo(t, s, l) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize <= size);
    MAPD_CHECK_GL_ERROR(
        glUniform2fv(location, attrSize, static_cast<const GLfloat*>(data)));
  }
};

struct Uniform3fAttr : UniformAttrInfo {
  Uniform3fAttr(const GLenum t, const GLint s, const GLuint l)
      : UniformAttrInfo(t, s, l) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize <= size);
    MAPD_CHECK_GL_ERROR(
        glUniform3fv(location, attrSize, static_cast<const GLfloat*>(data)));
  }
};

struct Uniform4fAttr : UniformAttrInfo {
  Uniform4fAttr(const GLenum t, const GLint s, const GLuint l)
      : UniformAttrInfo(t, s, l) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize <= size);
    MAPD_CHECK_GL_ERROR(
        glUniform4fv(location, attrSize, static_cast<const GLfloat*>(data)));
  }
};

struct Uniform1dAttr : UniformAttrInfo {
  Uniform1dAttr(const GLenum t, const GLint s, const GLuint l)
      : UniformAttrInfo(t, s, l) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize <= size);
    MAPD_CHECK_GL_ERROR(
        glUniform1dv(location, attrSize, static_cast<const GLdouble*>(data)));
  }
};

struct Uniform2dAttr : UniformAttrInfo {
  Uniform2dAttr(const GLenum t, const GLint s, GLuint l) : UniformAttrInfo(t, s, l) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize <= size);
    MAPD_CHECK_GL_ERROR(
        glUniform2dv(location, attrSize, static_cast<const GLdouble*>(data)));
  }
};

struct Uniform3dAttr : UniformAttrInfo {
  Uniform3dAttr(const GLenum t, const GLint s, GLuint l) : UniformAttrInfo(t, s, l) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize <= size);
    MAPD_CHECK_GL_ERROR(
        glUniform3dv(location, attrSize, static_cast<const GLdouble*>(data)));
  }
};

struct Uniform4dAttr : UniformAttrInfo {
  Uniform4dAttr(const GLenum t, const GLint s, GLuint l) : UniformAttrInfo(t, s, l) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize <= size);
    MAPD_CHECK_GL_ERROR(
        glUniform4dv(location, attrSize, static_cast<const GLdouble*>(data)));
  }
};

struct UniformMatrix2x2fAttr : UniformMatrixAttr {
  UniformMatrix2x2fAttr(const GLenum t, const GLint s, const GLuint l)
      : UniformMatrixAttr(t, s, l, 2, 2) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize == 4);
    MAPD_CHECK_GL_ERROR(
        glUniformMatrix2fv(location, size, transpose, static_cast<const GLfloat*>(data)));
  }
};

struct UniformMatrix3x3fAttr : UniformMatrixAttr {
  UniformMatrix3x3fAttr(const GLenum t, const GLint s, GLuint l)
      : UniformMatrixAttr(t, s, l, 3, 3) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize == 9);
    MAPD_CHECK_GL_ERROR(
        glUniformMatrix3fv(location, size, transpose, static_cast<const GLfloat*>(data)));
  }
};

struct UniformMatrix4x4fAttr : UniformMatrixAttr {
  UniformMatrix4x4fAttr(const GLenum t, const GLint s, GLuint l)
      : UniformMatrixAttr(t, s, l, 4, 4) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize == 16);
    MAPD_CHECK_GL_ERROR(
        glUniformMatrix4fv(location, size, transpose, static_cast<const GLfloat*>(data)));
  }
};

struct UniformMatrix2x3fAttr : UniformMatrixAttr {
  UniformMatrix2x3fAttr(const GLenum t, const GLint s, GLuint l)
      : UniformMatrixAttr(t, s, l, 2, 3) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize == 6);
    MAPD_CHECK_GL_ERROR(glUniformMatrix2x3fv(
        location, size, transpose, static_cast<const GLfloat*>(data)));
  }
};

struct UniformMatrix3x2fAttr : UniformMatrixAttr {
  UniformMatrix3x2fAttr(const GLenum t, const GLint s, GLuint l)
      : UniformMatrixAttr(t, s, l, 3, 2) {}
  void setAttr(const void* data, GLint const attrSize) {
    CHECK(attrSize == 6);
    MAPD_CHECK_GL_ERROR(glUniformMatrix3x2fv(
        location, size, transpose, static_cast<const GLfloat*>(data)));
  }
};

struct UniformMatrix2x4fAttr : UniformMatrixAttr {
  UniformMatrix2x4fAttr(const GLenum t, const GLint s, GLuint l)
      : UniformMatrixAttr(t, s, l, 2, 4) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize == 8);
    MAPD_CHECK_GL_ERROR(glUniformMatrix2x4fv(
        location, size, transpose, static_cast<const GLfloat*>(data)));
  }
};

struct UniformMatrix4x2fAttr : UniformMatrixAttr {
  UniformMatrix4x2fAttr(const GLenum t, const GLint s, GLuint l)
      : UniformMatrixAttr(t, s, l, 4, 2) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize == 8);
    MAPD_CHECK_GL_ERROR(glUniformMatrix4x2fv(
        location, size, transpose, static_cast<const GLfloat*>(data)));
  }
};

struct UniformMatrix3x4fAttr : UniformMatrixAttr {
  UniformMatrix3x4fAttr(const GLenum t, const GLint s, GLuint l)
      : UniformMatrixAttr(t, s, l, 3, 4) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize == 12);
    MAPD_CHECK_GL_ERROR(glUniformMatrix3x4fv(
        location, size, transpose, static_cast<const GLfloat*>(data)));
  }
};

struct UniformMatrix4x3fAttr : UniformMatrixAttr {
  UniformMatrix4x3fAttr(const GLenum t, const GLint s, GLuint l)
      : UniformMatrixAttr(t, s, l, 4, 3) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize == 12);
    MAPD_CHECK_GL_ERROR(glUniformMatrix4x3fv(
        location, size, transpose, static_cast<const GLfloat*>(data)));
  }
};

struct UniformMatrix2x2dAttr : UniformMatrixAttr {
  UniformMatrix2x2dAttr(const GLenum t, const GLint s, const GLuint l)
      : UniformMatrixAttr(t, s, l, 2, 2) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize == 4);
    MAPD_CHECK_GL_ERROR(glUniformMatrix2dv(
        location, size, transpose, static_cast<const GLdouble*>(data)));
  }
};

struct UniformMatrix3x3dAttr : UniformMatrixAttr {
  UniformMatrix3x3dAttr(const GLenum t, const GLint s, GLuint l)
      : UniformMatrixAttr(t, s, l, 3, 3) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize == 9);
    MAPD_CHECK_GL_ERROR(glUniformMatrix3dv(
        location, size, transpose, static_cast<const GLdouble*>(data)));
  }
};

struct UniformMatrix4x4dAttr : UniformMatrixAttr {
  UniformMatrix4x4dAttr(const GLenum t, const GLint s, GLuint l)
      : UniformMatrixAttr(t, s, l, 4, 4) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize == 16);
    MAPD_CHECK_GL_ERROR(glUniformMatrix4dv(
        location, size, transpose, static_cast<const GLdouble*>(data)));
  }
};

struct UniformMatrix2x3dAttr : UniformMatrixAttr {
  UniformMatrix2x3dAttr(const GLenum t, const GLint s, GLuint l)
      : UniformMatrixAttr(t, s, l, 2, 3) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize == 6);
    MAPD_CHECK_GL_ERROR(glUniformMatrix2x3dv(
        location, size, transpose, static_cast<const GLdouble*>(data)));
  }
};

struct UniformMatrix3x2dAttr : UniformMatrixAttr {
  UniformMatrix3x2dAttr(const GLenum t, const GLint s, GLuint l)
      : UniformMatrixAttr(t, s, l, 3, 2) {}
  void setAttr(const void* data, GLint const attrSize) {
    CHECK(attrSize == 6);
    MAPD_CHECK_GL_ERROR(glUniformMatrix3x2dv(
        location, size, transpose, static_cast<const GLdouble*>(data)));
  }
};

struct UniformMatrix2x4dAttr : UniformMatrixAttr {
  UniformMatrix2x4dAttr(const GLenum t, const GLint s, GLuint l)
      : UniformMatrixAttr(t, s, l, 2, 4) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize == 8);
    MAPD_CHECK_GL_ERROR(glUniformMatrix2x4dv(
        location, size, transpose, static_cast<const GLdouble*>(data)));
  }
};

struct UniformMatrix4x2dAttr : UniformMatrixAttr {
  UniformMatrix4x2dAttr(const GLenum t, const GLint s, GLuint l)
      : UniformMatrixAttr(t, s, l, 4, 2) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize == 8);
    MAPD_CHECK_GL_ERROR(glUniformMatrix4x2dv(
        location, size, transpose, static_cast<const GLdouble*>(data)));
  }
};

struct UniformMatrix3x4dAttr : UniformMatrixAttr {
  UniformMatrix3x4dAttr(const GLenum t, const GLint s, GLuint l)
      : UniformMatrixAttr(t, s, l, 3, 4) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize == 12);
    MAPD_CHECK_GL_ERROR(glUniformMatrix3x4dv(
        location, size, transpose, static_cast<const GLdouble*>(data)));
  }
};

struct UniformMatrix4x3dAttr : UniformMatrixAttr {
  UniformMatrix4x3dAttr(const GLenum t, const GLint s, GLuint l)
      : UniformMatrixAttr(t, s, l, 4, 3) {}
  void setAttr(const void* data, const GLint attrSize) {
    CHECK(attrSize == 12);
    MAPD_CHECK_GL_ERROR(glUniformMatrix4x3dv(
        location, size, transpose, static_cast<const GLdouble*>(data)));
  }
};

UniformSamplerAttr::UniformSamplerAttr(const GLenum t,
                                       const GLint s,
                                       const GLuint l,
                                       const GLenum target,
                                       const GLenum startTxImgUnit)
    : UniformAttrInfo(t, s, l), target(target), startTexImgUnit(startTxImgUnit) {}

void UniformSamplerAttr::setAttr(const void* data, const GLint attrSize) {
  CHECK(attrSize <= size);

  // TODO(croot): throw an warning for 2 samplers bound to the same texture unit?
  RUNTIME_EX_ASSERT(
      static_cast<unsigned int>(startTexImgUnit) >=
          static_cast<unsigned int>(GL_TEXTURE0),
      "Uniform sampler2d has not been properly initialized with a texture image unit.");

  // NOTE: callers of this function will need to update the state to match the
  // texture bind that is done here.
  const GLuint* textureIds = static_cast<const GLuint*>(data);

  for (int i = 0; i < attrSize; ++i) {
    // TODO(croot): should I always set the binding point?
    // i.e. glUniform1i(location, startTexImgUnit + i);
    // or will doing that once always keep it set for the shader?
    auto texunit = static_cast<GLenum>(static_cast<int>(startTexImgUnit) + i);
    MAPD_CHECK_GL_ERROR(glActiveTexture(texunit));

    // TODO(croot): it appears that there's an underlying state with the active texture
    // unit. For example, if the active texture unit is GL_TEXTURE0 and then a texture
    // is bound to GL_TEXTURE_2D and GL_TEXTURE_2D_ARRAY, and then switch to
    // the active texture unit GL_TEXTURE1, then there will be no textures bound
    // to GL_TEXTURE_2D or GL_TEXTURE_2D_ARRAY. Then, when switching back to
    // active texture GL_TEXTURE0, the previous texture binding state when
    // GL_TEXTURE0 was previously active is restored.
    // This counters how the internal state is managed. So, for now we are going
    // to clear out the texture binding state when this function is called,
    // but it would be better to hold an API to GLBindState to handle
    // the active texture unit in addition to the texture binding state.

    // unset all the texture bindings for the active texture
    // TODO(croot): Is there ever a case where we want to keep these bindings->active
    // texture unit alive? If so, we need to build a more appropriate API to handle
    // texture image units-to-texture bindings
    MAPD_CHECK_GL_ERROR(
        glBindTextureUnit(static_cast<int>(texunit) - static_cast<int>(GL_TEXTURE0), 0));

    // now bind the texture to the active texture unit
    MAPD_CHECK_GL_ERROR(glBindTexture(target, textureIds[i]));
  }
}

GLenum UniformSamplerAttr::setTexImgUnit(const GLenum texImgUnit, const int numElems) {
  GLint maxTexImgUnits;
  MAPD_CHECK_GL_ERROR(
      glGetIntegerv(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, &maxTexImgUnits));

  const int sizeToUse = (numElems >= 0 ? std::min(numElems, size) : size);
  CHECK_GT(sizeToUse, 0);

  RUNTIME_EX_ASSERT(
      texImgUnit >= GL_TEXTURE0 && texImgUnit + size <= GL_TEXTURE0 + maxTexImgUnits,
      "Invalid start texture image unit set for uniform sampler attr. Start texture "
      "image unit: " +
          std::to_string(static_cast<int>(texImgUnit)) + " + number of samplers: " +
          std::to_string(size) + " is not in the texture image unit range: [" +
          std::to_string(static_cast<int>(GL_TEXTURE0)) + ", " +
          std::to_string(static_cast<int>(GL_TEXTURE0) + maxTexImgUnits) + "]");

  GLint lastUsedUnit = static_cast<int>(texImgUnit);
  std::vector<GLint> usedImgUnits(sizeToUse);
  std::generate(usedImgUnits.begin(), usedImgUnits.end(), [&lastUsedUnit] {
    return lastUsedUnit++ - static_cast<int>(GL_TEXTURE0);
  });

  // TODO(croot): use glBindTextures​(GLuint first​, GLsizei count​, const GLuint
  // *textures​) instead as described here:
  // https://www.opengl.org/wiki/Sampler_(GLSL)#Multibind_and_textures
  MAPD_CHECK_GL_ERROR(glUniform1iv(location, sizeToUse, &usedImgUnits[0]));

  startTexImgUnit = texImgUnit;
  return static_cast<GLenum>(usedImgUnits.back() + static_cast<int>(GL_TEXTURE0));
}

UniformImageLoadStoreAttr::UniformImageLoadStoreAttr(const GLenum t,
                                                     const GLint s,
                                                     const GLuint l,
                                                     const GLenum format,
                                                     const GLenum access,
                                                     const bool isMultisampled,
                                                     const GLint startImgUnit)
    : UniformAttrInfo(t, s, l)
    , format(format)
    , access(access)
    , isMultisampled(isMultisampled)
    , startImgUnit(startImgUnit) {}

void UniformImageLoadStoreAttr::setAttr(const void* data, const GLint attrSize) {
  setAttr(data, attrSize, false, 0);
}

void UniformImageLoadStoreAttr::setAttr(const void* data,
                                        const GLint attrSize,
                                        const bool layered,
                                        const int layerIdx) {
  CHECK(attrSize <= size);

  // TODO(croot): throw an warning for 2 samplers bound to the same texture unit?
  RUNTIME_EX_ASSERT(
      startImgUnit >= 0,
      "Uniform image load store has not been properly initialized with an image unit.");

  const GLuint* textureIds = static_cast<const GLuint*>(data);
  for (int i = 0; i < attrSize; ++i) {
    // TODO(croot): should I always set the binding point?
    // i.e. glUniform1i(location, startImgUnit + i);
    // or will doing that once always keep it set for the shader?

    // TODO(croot): support mipmaps
    MAPD_CHECK_GL_ERROR(glBindImageTexture(
        startImgUnit + i, textureIds[i], 0, layered, layerIdx, access, format));
  }
}

void UniformImageLoadStoreAttr::setImgUnit(const GLint imgUnit, const GLint attrSize) {
  GLint maxImgUnits;
  // TODO(croot): check the max number of image units in the shader stage?
  // i.e. glGetIntegerv(GL_MAX_VERTEX_IMAGE_UNIFORMS, ...)
  // See: https://www.opengl.org/wiki/Image_Load_Store#Images_in_the_context

  CHECK(attrSize <= size);

  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_MAX_IMAGE_UNITS, &maxImgUnits));

  RUNTIME_EX_ASSERT(
      imgUnit >= 0 && imgUnit + size <= maxImgUnits,
      "Invalid start image unit set for uniform image load store attr. Start image "
      "unit: " +
          std::to_string(imgUnit) +
          " + number of image load stores in attr: " + std::to_string(size) +
          " is not in the image unit range: [0, " + std::to_string(maxImgUnits) + "]");

  for (int i = 0; i < attrSize; ++i) {
    // TODO(croot): use glBindTextures​(GLuint first​, GLsizei count​, const GLuint
    // *textures​) instead as described here:
    // https://www.opengl.org/wiki/Sampler_(GLSL)#Multibind_and_textures
    MAPD_CHECK_GL_ERROR(glUniform1i(location, imgUnit + i));
  }

  startImgUnit = imgUnit;
}

ShaderBlockAttrInfo::ShaderBlockAttrInfo(const GLBufferType bufferType,
                                         const GLShaderShPtr& shaderPtr,
                                         const std::string& blockName,
                                         const GLint blockIndex,
                                         const GLint bufferSize,
                                         const GLint bufferBindingIndex,
                                         const ShaderBlockLayoutType layoutType)
    : bufferType(bufferType)
    , blockName(blockName)
    , blockIndex(blockIndex)
    , bufferSize(bufferSize)
    , bufferBindingIndex(bufferBindingIndex)
    , blockLayoutPtr(
          new GLShaderBlockLayout(bufferType, layoutType, shaderPtr, bufferSize)) {}

void ShaderBlockAttrInfo::setBufferBinding(const GLuint programId,
                                           const GLint bindingIndex) {
  // TODO(croot): check that this binding index isn't in use elsewhere?
  // What happens in that case?
  switch (bufferType) {
    case GLBufferType::UNIFORM_BUFFER:
      MAPD_CHECK_GL_ERROR(glUniformBlockBinding(programId, blockIndex, bindingIndex));
      break;
    case GLBufferType::SHADER_STORAGE_BUFFER:
      MAPD_CHECK_GL_ERROR(
          glShaderStorageBlockBinding(programId, blockIndex, bindingIndex));
      break;
    default:
      CHECK(false);
  }
  bufferBindingIndex = bindingIndex;
}

void ShaderBlockAttrInfo::bindBuffer(const GLuint bufferId) {
  // TODO(croot): check that the buffer is valid...
  // TODO(croot): what about buffer size?
  switch (bufferType) {
    case GLBufferType::UNIFORM_BUFFER:
      MAPD_CHECK_GL_ERROR(
          glBindBufferBase(gl::GL_UNIFORM_BUFFER, bufferBindingIndex, bufferId));
      break;
    case GLBufferType::SHADER_STORAGE_BUFFER:
      MAPD_CHECK_GL_ERROR(
          glBindBufferBase(gl::GL_SHADER_STORAGE_BUFFER, bufferBindingIndex, bufferId));
      break;
    default:
      CHECK(false);
  }
}

void ShaderBlockAttrInfo::bindBuffer(const GLuint bufferId,
                                     const size_t offsetBytes,
                                     const size_t sizeBytes) {
  // TODO(croot): check that the buffer is valid...
  // TODO(croot): what about buffer size?
  switch (bufferType) {
    case GLBufferType::UNIFORM_BUFFER:
      MAPD_CHECK_GL_ERROR(glBindBufferRange(
          gl::GL_UNIFORM_BUFFER, bufferBindingIndex, bufferId, offsetBytes, sizeBytes));
      break;
    case GLBufferType::SHADER_STORAGE_BUFFER:
      MAPD_CHECK_GL_ERROR(glBindBufferRange(gl::GL_SHADER_STORAGE_BUFFER,
                                            bufferBindingIndex,
                                            bufferId,
                                            offsetBytes,
                                            sizeBytes));
      break;
    default:
      CHECK(false);
  }
}

void ShaderBlockAttrInfo::addActiveAttr(const std::string& attrName,
                                        const GLenum type,
                                        const GLint size,
                                        const GLuint idx,
                                        const bool useInt64) {
  activeAttrs.insert(
      make_pair(attrName, createUniformAttrInfoPtr(type, size, -1, useInt64)));

  ShaderBlockLayoutType layoutType = blockLayoutPtr->getLayoutType();
  bool usePublicAddAttr = false;
  if (layoutType == ShaderBlockLayoutType::STD140 ||
      layoutType == ShaderBlockLayoutType::STD430) {
    usePublicAddAttr = true;
  }

  if (useInt64) {
    switch (type) {
      case GL_INT64_NV:
        if (usePublicAddAttr) {
          blockLayoutPtr->addAttribute<int64_t>(attrName);
        } else {
          blockLayoutPtr->addAttribute<int64_t>(attrName, idx);
        }
        return;
      case GL_INT64_VEC2_NV:
        if (usePublicAddAttr) {
          blockLayoutPtr->addAttribute<int64_t, 2>(attrName);
        } else {
          blockLayoutPtr->addAttribute<int64_t, 2>(attrName, idx);
        }
        return;
      case GL_INT64_VEC3_NV:
        if (usePublicAddAttr) {
          blockLayoutPtr->addAttribute<int64_t, 3>(attrName);
        } else {
          blockLayoutPtr->addAttribute<int64_t, 3>(attrName, idx);
        }
        return;
      case GL_INT64_VEC4_NV:
        if (usePublicAddAttr) {
          blockLayoutPtr->addAttribute<int64_t, 4>(attrName);
        } else {
          blockLayoutPtr->addAttribute<int64_t, 4>(attrName, idx);
        }
        return;
      case GL_UNSIGNED_INT64_NV:
        if (usePublicAddAttr) {
          blockLayoutPtr->addAttribute<uint64_t>(attrName);
        } else {
          blockLayoutPtr->addAttribute<uint64_t>(attrName, idx);
        }
        return;
      case GL_UNSIGNED_INT64_VEC2_NV:
        if (usePublicAddAttr) {
          blockLayoutPtr->addAttribute<uint64_t, 2>(attrName);
        } else {
          blockLayoutPtr->addAttribute<uint64_t, 2>(attrName, idx);
        }
        return;
      case GL_UNSIGNED_INT64_VEC3_NV:
        if (usePublicAddAttr) {
          blockLayoutPtr->addAttribute<uint64_t, 3>(attrName);
        } else {
          blockLayoutPtr->addAttribute<uint64_t, 3>(attrName, idx);
        }
        return;
      case GL_UNSIGNED_INT64_VEC4_NV:
        if (usePublicAddAttr) {
          blockLayoutPtr->addAttribute<uint64_t, 4>(attrName);
        } else {
          blockLayoutPtr->addAttribute<uint64_t, 4>(attrName, idx);
        }
        return;
      default: {
      }  // let pass thru. Error will be thrown by default catch in later switch.
    }
  }

  switch (type) {
    case GL_UNSIGNED_INT:
      if (usePublicAddAttr) {
        blockLayoutPtr->addAttribute<unsigned int>(attrName);
      } else {
        blockLayoutPtr->addAttribute<unsigned int>(attrName, idx);
      }
      return;
    case GL_UNSIGNED_INT_VEC2:
      if (usePublicAddAttr) {
        blockLayoutPtr->addAttribute<unsigned int, 2>(attrName);
      } else {
        blockLayoutPtr->addAttribute<unsigned int, 2>(attrName, idx);
      }
      return;
    case GL_UNSIGNED_INT_VEC3:
      if (usePublicAddAttr) {
        blockLayoutPtr->addAttribute<unsigned int, 3>(attrName);
      } else {
        blockLayoutPtr->addAttribute<unsigned int, 3>(attrName, idx);
      }
      return;
    case GL_UNSIGNED_INT_VEC4:
      if (usePublicAddAttr) {
        blockLayoutPtr->addAttribute<unsigned int, 4>(attrName);
      } else {
        blockLayoutPtr->addAttribute<unsigned int, 4>(attrName, idx);
      }
      return;

    case GL_INT:
      if (usePublicAddAttr) {
        blockLayoutPtr->addAttribute<int>(attrName);
      } else {
        blockLayoutPtr->addAttribute<int>(attrName, idx);
      }
      return;
    case GL_INT_VEC2:
      if (usePublicAddAttr) {
        blockLayoutPtr->addAttribute<int, 2>(attrName);
      } else {
        blockLayoutPtr->addAttribute<int, 2>(attrName, idx);
      }
      return;
    case GL_INT_VEC3:
      if (usePublicAddAttr) {
        blockLayoutPtr->addAttribute<int, 3>(attrName);
      } else {
        blockLayoutPtr->addAttribute<int, 3>(attrName, idx);
      }
      return;
    case GL_INT_VEC4:
      if (usePublicAddAttr) {
        blockLayoutPtr->addAttribute<int, 4>(attrName);
      } else {
        blockLayoutPtr->addAttribute<int, 4>(attrName, idx);
      }
      return;

    case GL_FLOAT:
      if (usePublicAddAttr) {
        blockLayoutPtr->addAttribute<float>(attrName);
      } else {
        blockLayoutPtr->addAttribute<float>(attrName, idx);
      }
      return;
    case GL_FLOAT_VEC2:
      if (usePublicAddAttr) {
        blockLayoutPtr->addAttribute<float, 2>(attrName);
      } else {
        blockLayoutPtr->addAttribute<float, 2>(attrName, idx);
      }
      return;
    case GL_FLOAT_VEC3:
      if (usePublicAddAttr) {
        blockLayoutPtr->addAttribute<float, 3>(attrName);
      } else {
        blockLayoutPtr->addAttribute<float, 3>(attrName, idx);
      }
      return;
    case GL_FLOAT_VEC4:
      if (usePublicAddAttr) {
        blockLayoutPtr->addAttribute<float, 4>(attrName);
      } else {
        blockLayoutPtr->addAttribute<float, 4>(attrName, idx);
      }
      return;

    case GL_DOUBLE:
      if (usePublicAddAttr) {
        blockLayoutPtr->addAttribute<double>(attrName);
      } else {
        blockLayoutPtr->addAttribute<double>(attrName, idx);
      }
      return;
    case GL_DOUBLE_VEC2:
      if (usePublicAddAttr) {
        blockLayoutPtr->addAttribute<double, 2>(attrName);
      } else {
        blockLayoutPtr->addAttribute<double, 2>(attrName, idx);
      }
      return;
    case GL_DOUBLE_VEC3:
      if (usePublicAddAttr) {
        blockLayoutPtr->addAttribute<double, 3>(attrName);
      } else {
        blockLayoutPtr->addAttribute<double, 3>(attrName, idx);
      }
      return;
    case GL_DOUBLE_VEC4:
      if (usePublicAddAttr) {
        blockLayoutPtr->addAttribute<double, 4>(attrName);
      } else {
        blockLayoutPtr->addAttribute<double, 4>(attrName, idx);
      }
      return;

      // case GL_SAMPLER_1D:
      // case GL_SAMPLER_1D_ARRAY:

      // case GL_SAMPLER_1D_SHADOW:
      // case GL_SAMPLER_1D_ARRAY_SHADOW:

      // case GL_INT_SAMPLER_1D:
      // case GL_INT_SAMPLER_1D_ARRAY:

      // case GL_UNSIGNED_INT_SAMPLER_1D:
      // case GL_UNSIGNED_INT_SAMPLER_1D_ARRAY:

      // TODO(croot): for samplers, the texture image unit can be set according to
      // https://www.opengl.org/wiki/Sampler_(GLSL)#Version_4.20_binding
      // i.e. layout(binding=0) uniform sampler2D diffuseTex;
      // but I can't determine how to find out what that binding is with any
      // of the opengl program introspection methods. So, I may need to do
      // a scan of the shader source myself to determine that.
      // case GL_SAMPLER_2D:
      // case GL_SAMPLER_2D_ARRAY:
      // case GL_SAMPLER_2D_MULTISAMPLE:
      // case GL_SAMPLER_2D_MULTISAMPLE_ARRAY:

      // case GL_SAMPLER_2D_SHADOW:
      // case GL_SAMPLER_2D_ARRAY_SHADOW:

      // case GL_INT_SAMPLER_2D:
      // case GL_INT_SAMPLER_2D_ARRAY:
      // case GL_INT_SAMPLER_2D_MULTISAMPLE:
      // case GL_INT_SAMPLER_2D_MULTISAMPLE_ARRAY:

      // case GL_UNSIGNED_INT_SAMPLER_2D:
      // case GL_UNSIGNED_INT_SAMPLER_2D_ARRAY:
      // case GL_UNSIGNED_INT_SAMPLER_2D_MULTISAMPLE:
      // case GL_UNSIGNED_INT_SAMPLER_2D_MULTISAMPLE_ARRAY:

      // case GL_SAMPLER_3D:
      // case GL_INT_SAMPLER_3D:
      // case GL_UNSIGNED_INT_SAMPLER_3D:

      // case GL_SAMPLER_CUBE:
      // case GL_SAMPLER_CUBE_SHADOW:
      // case GL_INT_SAMPLER_CUBE:
      // case GL_UNSIGNED_INT_SAMPLER_CUBE:

      // case GL_SAMPLER_BUFFER:
      // case GL_INT_SAMPLER_BUFFER:
      // case GL_UNSIGNED_INT_SAMPLER_BUFFER:

      // case GL_SAMPLER_2D_RECT:
      // case GL_SAMPLER_2D_RECT_SHADOW:
      // case GL_INT_SAMPLER_2D_RECT:
      // case GL_UNSIGNED_INT_SAMPLER_2D_RECT:

    default:
      // TODO(croot): throw an error instead?
      LOG(WARNING)
          << "GL type: " << type
          << " is not a currently supported type for buffer-backed uniform block.";
  }
}

static GLenum getSubroutineType(const GLenum stage) {
  switch (stage) {
    case GL_VERTEX_SHADER:
      return GL_VERTEX_SUBROUTINE;
    case GL_FRAGMENT_SHADER:
      return GL_FRAGMENT_SUBROUTINE;
    case GL_GEOMETRY_SHADER:
      return GL_GEOMETRY_SUBROUTINE;
    default:
      THROW_RUNTIME_EX("Subroutines are not currently supported in shader stage " +
                       std::to_string(static_cast<int>(stage)));
  }
}

UniformSubroutineAttrInfo::UniformSubroutineAttrInfo(
    const std::string& subroutineName,
    const GLint sz,
    const GLuint loc,
    const GLint index,
    const GLenum shaderStage,
    const std::unordered_map<std::string, GLuint>& compatibleSubroutines)
    : UniformAttrInfo(getSubroutineType(shaderStage), sz, loc)
    , subroutineName(subroutineName)
    , index(index)
    , shaderStage(shaderStage)
    , compatibleSubroutines(compatibleSubroutines) {}

void UniformSubroutineAttrInfo::setAttr(const void* data, const GLint attrSize) {
  THROW_RUNTIME_EX("UniformSubroutineAttrInfo::setAttr() is not implemented yet.");
}

GLuint UniformSubroutineAttrInfo::getCompatibleSubroutineIndex(
    const std::string& compatibleSubroutine) {
  auto itr = compatibleSubroutines.find(compatibleSubroutine);
  RUNTIME_EX_ASSERT(itr != compatibleSubroutines.end(),
                    "The GLSL function/subroutine \"" + compatibleSubroutine +
                        "\" either does not exist or is not compatible with the uniform "
                        "subroutine attr \"" +
                        subroutineName + "\".");

  // TODO(croot): As indicated here:
  // https://www.opengl.org/wiki/Shader_Subroutine#Runtime_selection
  // The subroutine selection is not actually part of the program but a
  // context state attribute -- given that, should we move this to
  // GLBindState somewhere? That's not as logical given the
  // "shader" object here, but it would ensure things are in
  // sync in that way, particularly if there's ever a case where
  // the state is saved/restored.
  // MAPD_CHECK_GL_ERROR(glUniformSubroutinesuiv(shaderStage, size, &(itr->second)));
  return itr->second;
}

std::unique_ptr<UniformAttrInfo> createUniformAttrInfoPtr(const GLenum type,
                                                          const GLint size,
                                                          const GLuint location,
                                                          bool useInt64) {
  if (useInt64) {
    switch (type) {
      case GL_INT64_NV:
        return std::make_unique<Uniform1i64Attr>(type, size, location);
      case GL_INT64_VEC2_NV:
        return std::make_unique<Uniform2i64Attr>(type, size, location);
      case GL_INT64_VEC3_NV:
        return std::make_unique<Uniform3i64Attr>(type, size, location);
      case GL_INT64_VEC4_NV:
        return std::make_unique<Uniform4i64Attr>(type, size, location);
      case GL_UNSIGNED_INT64_NV:
        return std::make_unique<Uniform1ui64Attr>(type, size, location);
      case GL_UNSIGNED_INT64_VEC2_NV:
        return std::make_unique<Uniform2ui64Attr>(type, size, location);
      case GL_UNSIGNED_INT64_VEC3_NV:
        return std::make_unique<Uniform3ui64Attr>(type, size, location);
      case GL_UNSIGNED_INT64_VEC4_NV:
        return std::make_unique<Uniform4ui64Attr>(type, size, location);
      default: {}  // let next switch handle the error
    }
  }

  switch (type) {
    // NOTE: uniform booleans can be set using
    // any of the ui/i/f constructs. It does
    // not have one of its own.
    case GL_BOOL:
      return std::make_unique<Uniform1iAttr>(type, size, location);
    case GL_BOOL_VEC2:
      return std::make_unique<Uniform2iAttr>(type, size, location);
    case GL_BOOL_VEC3:
      return std::make_unique<Uniform3iAttr>(type, size, location);
    case GL_BOOL_VEC4:
      return std::make_unique<Uniform4iAttr>(type, size, location);

    case GL_UNSIGNED_INT:
      return std::make_unique<Uniform1uiAttr>(type, size, location);
    case GL_UNSIGNED_INT_VEC2:
      return std::make_unique<Uniform2uiAttr>(type, size, location);
    case GL_UNSIGNED_INT_VEC3:
      return std::make_unique<Uniform3uiAttr>(type, size, location);
    case GL_UNSIGNED_INT_VEC4:
      return std::make_unique<Uniform4uiAttr>(type, size, location);

    case GL_INT:
      return std::make_unique<Uniform1iAttr>(type, size, location);
    case GL_INT_VEC2:
      return std::make_unique<Uniform2iAttr>(type, size, location);
    case GL_INT_VEC3:
      return std::make_unique<Uniform3iAttr>(type, size, location);
    case GL_INT_VEC4:
      return std::make_unique<Uniform4iAttr>(type, size, location);

    case GL_FLOAT:
      return std::make_unique<Uniform1fAttr>(type, size, location);
    case GL_FLOAT_VEC2:
      return std::make_unique<Uniform2fAttr>(type, size, location);
    case GL_FLOAT_VEC3:
      return std::make_unique<Uniform3fAttr>(type, size, location);
    case GL_FLOAT_VEC4:
      return std::make_unique<Uniform4fAttr>(type, size, location);

    case GL_DOUBLE:
      return std::make_unique<Uniform1dAttr>(type, size, location);
    case GL_DOUBLE_VEC2:
      return std::make_unique<Uniform2dAttr>(type, size, location);
    case GL_DOUBLE_VEC3:
      return std::make_unique<Uniform3dAttr>(type, size, location);
    case GL_DOUBLE_VEC4:
      return std::make_unique<Uniform4dAttr>(type, size, location);

      // case GL_SAMPLER_1D:
      // case GL_IMAGE_1D:
      // case GL_SAMPLER_1D_ARRAY:
      // case GL_IMAGE_1D_ARRAY:

      // case GL_SAMPLER_1D_SHADOW:
      // case GL_SAMPLER_1D_ARRAY_SHADOW:

      // case GL_INT_SAMPLER_1D:
      // case GL_INT_IMAGE_1D:
      // case GL_INT_SAMPLER_1D_ARRAY:
      // case GL_INT_IMAGE_1D_ARRAY:

      // case GL_UNSIGNED_INT_SAMPLER_1D:
      // case GL_UNSIGNED_INT_IMAGE_1D:
      // case GL_UNSIGNED_INT_SAMPLER_1D_ARRAY:
      // case GL_UNSIGNED_INT_IMAGE_1D_ARRAY:

      // TODO(croot): for samplers, the texture image unit can be set according to
      // https://www.opengl.org/wiki/Sampler_(GLSL)#Version_4.20_binding
      // i.e. layout(binding=0) uniform sampler2D diffuseTex;
      // but I can't determine how to find out what that binding is with any
      // of the opengl program introspection methods. So, I may need to do
      // a scan of the shader source myself to determine that.

      // TODO(croot): for image load store attrs, the format, access type, and
      // the image unit can be set according to
      // https://www.opengl.org/wiki/Image_Load_Store#Images_in_the_context
      // i.e. layout(r32ui, binding=0) uniform coherent image2D image;
      // but I can't determine how to find out what the format, access type,
      // or binding is with any of the opengl program introspection methods.
      // So, I may need to do a scan of the shader source myself to determine that.
      //
      // One possible way to do that is pass in the line from the shader
      // src that defines this attr and do the scan internally for the
      // attr types that require it.

    case GL_SAMPLER_2D:
      return std::make_unique<UniformSamplerAttr>(type, size, location, GL_TEXTURE_2D);
    // case GL_IMAGE_2D:
    //   break;
    case GL_SAMPLER_2D_ARRAY:
      return std::make_unique<UniformSamplerAttr>(
          type, size, location, GL_TEXTURE_2D_ARRAY);
    // case GL_IMAGE_2D_ARRAY:
    //   break;
    case GL_SAMPLER_2D_MULTISAMPLE:
      return std::make_unique<UniformSamplerAttr>(
          type, size, location, GL_TEXTURE_2D_MULTISAMPLE);
    // case GL_IMAGE_2D_MULTISAMPLE:
    //   break;
    case GL_SAMPLER_2D_MULTISAMPLE_ARRAY:
      return std::make_unique<UniformSamplerAttr>(
          type, size, location, GL_TEXTURE_2D_MULTISAMPLE_ARRAY);
      // case GL_IMAGE_2D_MULTISAMPLE_ARRAY:
      //   break;

      // case GL_SAMPLER_2D_SHADOW:
      // case GL_SAMPLER_2D_ARRAY_SHADOW:

    case GL_INT_SAMPLER_2D:
      return std::make_unique<UniformSamplerAttr>(type, size, location, GL_TEXTURE_2D);
    case GL_INT_IMAGE_2D:
      // TODO(croot): need to un-hardcode the GL_RG32I/GL_READ_WRITE/multisample/binding
      // attrs
      return std::make_unique<UniformImageLoadStoreAttr>(
          type, size, location, GL_R32I, GL_READ_WRITE, false, 0);
    case GL_INT_SAMPLER_2D_ARRAY:
      return std::make_unique<UniformSamplerAttr>(
          type, size, location, GL_TEXTURE_2D_ARRAY);
    case GL_INT_IMAGE_2D_ARRAY:
      // TODO(croot): need to un-hardcode the GL_RG32I/GL_READ_WRITE/multisample/binding
      // attrs
      return std::make_unique<UniformImageLoadStoreAttr>(
          type, size, location, GL_R32I, GL_READ_WRITE, false, 0);
    case GL_INT_SAMPLER_2D_MULTISAMPLE:
      return std::make_unique<UniformSamplerAttr>(
          type, size, location, GL_TEXTURE_2D_MULTISAMPLE);
    case GL_INT_IMAGE_2D_MULTISAMPLE:
      break;
    case GL_INT_SAMPLER_2D_MULTISAMPLE_ARRAY:
      return std::make_unique<UniformSamplerAttr>(
          type, size, location, GL_TEXTURE_2D_MULTISAMPLE_ARRAY);
    case GL_INT_IMAGE_2D_MULTISAMPLE_ARRAY:
      break;

    case GL_UNSIGNED_INT_SAMPLER_2D:
      return std::make_unique<UniformSamplerAttr>(type, size, location, GL_TEXTURE_2D);
    case GL_UNSIGNED_INT_IMAGE_2D:
      // TODO(croot): need to un-hardcode the GL_RG32UI/GL_READ_WRITE/multisample/binding
      // attrs
      return std::make_unique<UniformImageLoadStoreAttr>(
          type, size, location, GL_R32UI, GL_READ_WRITE, false, 0);
    case GL_UNSIGNED_INT_SAMPLER_2D_ARRAY:
      return std::make_unique<UniformSamplerAttr>(
          type, size, location, GL_TEXTURE_2D_ARRAY);
    case GL_UNSIGNED_INT_IMAGE_2D_ARRAY:
      // TODO(croot): need to un-hardcode the GL_RG32UI/GL_READ_WRITE/multisample/binding
      // attrs
      return std::make_unique<UniformImageLoadStoreAttr>(
          type, size, location, GL_R32UI, GL_READ_WRITE, false, 0);
    case GL_UNSIGNED_INT_SAMPLER_2D_MULTISAMPLE:
      return std::make_unique<UniformSamplerAttr>(
          type, size, location, GL_TEXTURE_2D_MULTISAMPLE);
    case GL_UNSIGNED_INT_IMAGE_2D_MULTISAMPLE:
      break;
    case GL_UNSIGNED_INT_SAMPLER_2D_MULTISAMPLE_ARRAY:
      return std::make_unique<UniformSamplerAttr>(
          type, size, location, GL_TEXTURE_2D_MULTISAMPLE_ARRAY);
    case GL_UNSIGNED_INT_IMAGE_2D_MULTISAMPLE_ARRAY:
      break;

      // case GL_SAMPLER_3D:
      // case GL_IMAGE_3D:
      // case GL_INT_SAMPLER_3D:
      // case GL_INT_IMAGE_3D:
      // case GL_UNSIGNED_INT_SAMPLER_3D:
      // case GL_UNSIGNED_INT_IMAGE_3D:

      // case GL_SAMPLER_CUBE:
      // case GL_IMAGE_CUBE:
      // case GL_SAMPLER_CUBE_SHADOW:
      // case GL_INT_SAMPLER_CUBE:
      // case GL_INT_IMAGE_CUBE:
      // case GL_UNSIGNED_INT_SAMPLER_CUBE:
      // case GL_UNSIGNED_INT_IMAGE_CUBE:

      // case GL_SAMPLER_BUFFER:
      // case GL_INT_SAMPLER_BUFFER:
      // case GL_UNSIGNED_INT_SAMPLER_BUFFER:

      // case GL_SAMPLER_2D_RECT:
      // case GL_IMAGE_2D_RECT:
      // case GL_SAMPLER_2D_RECT_SHADOW:
      // case GL_INT_SAMPLER_2D_RECT:
      // case GL_INT_IMAGE_2D_RECT:
      // case GL_UNSIGNED_INT_SAMPLER_2D_RECT:
      // case GL_UNSIGNED_INT_IMAGE_2D_RECT:

      // case GL_IMAGE_BUFFER:
      // case GL_INT_IMAGE_BUFFER:
      // case GL_UNSIGNED_INT_IMAGE_BUFFER:
      // case GL_IMAGE_CUBE_MAP_ARRAY:
      // case GL_INT_IMAGE_CUBE_MAP_ARRAY:
      // case GL_UNSIGNED_INT_IMAGE_CUBE_MAP_ARRAY:

    case GL_FLOAT_MAT2x3:
      return std::make_unique<UniformMatrix2x3fAttr>(type, size, location);
    case GL_FLOAT_MAT2x4:
      return std::make_unique<UniformMatrix2x4fAttr>(type, size, location);
    case GL_FLOAT_MAT3x2:
      return std::make_unique<UniformMatrix3x2fAttr>(type, size, location);
    case GL_FLOAT_MAT3x4:
      return std::make_unique<UniformMatrix3x4fAttr>(type, size, location);
    case GL_FLOAT_MAT4x2:
      return std::make_unique<UniformMatrix4x2fAttr>(type, size, location);
    case GL_FLOAT_MAT4x3:
      return std::make_unique<UniformMatrix4x3fAttr>(type, size, location);
    case GL_FLOAT_MAT2:
      return std::make_unique<UniformMatrix2x2fAttr>(type, size, location);
    case GL_FLOAT_MAT3:
      return std::make_unique<UniformMatrix3x3fAttr>(type, size, location);
    case GL_FLOAT_MAT4:
      return std::make_unique<UniformMatrix4x4fAttr>(type, size, location);

    case GL_DOUBLE_MAT2x3:
      return std::make_unique<UniformMatrix2x3dAttr>(type, size, location);
    case GL_DOUBLE_MAT2x4:
      return std::make_unique<UniformMatrix2x4dAttr>(type, size, location);
    case GL_DOUBLE_MAT3x2:
      return std::make_unique<UniformMatrix3x2dAttr>(type, size, location);
    case GL_DOUBLE_MAT3x4:
      return std::make_unique<UniformMatrix3x4dAttr>(type, size, location);
    case GL_DOUBLE_MAT4x2:
      return std::make_unique<UniformMatrix4x2dAttr>(type, size, location);
    case GL_DOUBLE_MAT4x3:
      return std::make_unique<UniformMatrix4x3dAttr>(type, size, location);
    case GL_DOUBLE_MAT2:
      return std::make_unique<UniformMatrix2x2dAttr>(type, size, location);
    case GL_DOUBLE_MAT3:
      return std::make_unique<UniformMatrix3x3dAttr>(type, size, location);
    case GL_DOUBLE_MAT4:
      return std::make_unique<UniformMatrix4x4dAttr>(type, size, location);

    default:
      THROW_RUNTIME_EX("createUniformAttrPtr(): GL type " +
                       std::to_string(static_cast<int>(type)) +
                       " is not yet a supported type.");
      break;
  }

  return nullptr;
}

}  // namespace GL
}  // namespace GfxDriver