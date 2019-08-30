#include <glbinding-aux/types_to_string.h>

#include "GLShaderAttrInfo.h"

#include "../GLResourceManager.h"
#include "../MapDGL.h"

#include <iostream>

using namespace gl;

namespace GfxDriver {
namespace GL {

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

ShaderBlockAttrInfo::ShaderBlockAttrInfo(const BufferType bufferType,
                                         const GLShaderShPtr& shaderPtr,
                                         const std::string& blockName,
                                         const GLint bufferSize,
                                         const GLint bufferBinding,
                                         const ShaderBlockLayoutType layoutType)
    : bufferType(bufferType)
    , blockName(blockName)
    , bufferSize(bufferSize)
    , bufferBinding(bufferBinding)
    , blockLayoutPtr(
          new GLShaderBlockLayout(bufferType, layoutType, shaderPtr, bufferSize)) {}

void ShaderBlockAttrInfo::bindBuffer(const GLuint bufferId) {
  // TODO(croot): check that the buffer is valid...
  // TODO(croot): what about buffer size?
  switch (bufferType) {
    case BufferType::kUniformBuffer:
      MAPD_CHECK_GL_ERROR(
          glBindBufferBase(gl::GL_UNIFORM_BUFFER, bufferBinding, bufferId));
      break;
    case BufferType::kShaderStorageBuffer:
      MAPD_CHECK_GL_ERROR(
          glBindBufferBase(gl::GL_SHADER_STORAGE_BUFFER, bufferBinding, bufferId));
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
    case BufferType::kUniformBuffer:
      MAPD_CHECK_GL_ERROR(glBindBufferRange(
          gl::GL_UNIFORM_BUFFER, bufferBinding, bufferId, offsetBytes, sizeBytes));
      break;
    case BufferType::kShaderStorageBuffer:
      MAPD_CHECK_GL_ERROR(glBindBufferRange(
          gl::GL_SHADER_STORAGE_BUFFER, bufferBinding, bufferId, offsetBytes, sizeBytes));
      break;
    default:
      CHECK(false);
  }
}

void ShaderBlockAttrInfo::addActiveAttr(const std::string& attrName,
                                        const GLenum type,
                                        const GLint size,
                                        const GLuint idx) {
  switch (type) {
    case GL_INT64_NV:
      blockLayoutPtr->addUniformAttrWithOffset<int64_t>(attrName, idx);
      return;
    case GL_INT64_VEC2_NV:
      blockLayoutPtr->addUniformAttrWithOffset<int64_t, 2>(attrName, idx);
      return;
    case GL_INT64_VEC3_NV:
      blockLayoutPtr->addUniformAttrWithOffset<int64_t, 3>(attrName, idx);
      return;
    case GL_INT64_VEC4_NV:
      blockLayoutPtr->addUniformAttrWithOffset<int64_t, 4>(attrName, idx);
      return;

    case GL_UNSIGNED_INT64_NV:
      blockLayoutPtr->addUniformAttrWithOffset<uint64_t>(attrName, idx);
      return;
    case GL_UNSIGNED_INT64_VEC2_NV:
      blockLayoutPtr->addUniformAttrWithOffset<uint64_t, 2>(attrName, idx);
      return;
    case GL_UNSIGNED_INT64_VEC3_NV:
      blockLayoutPtr->addUniformAttrWithOffset<uint64_t, 3>(attrName, idx);
      return;
    case GL_UNSIGNED_INT64_VEC4_NV:
      blockLayoutPtr->addUniformAttrWithOffset<uint64_t, 4>(attrName, idx);
      return;

    case GL_UNSIGNED_INT:
      blockLayoutPtr->addUniformAttrWithOffset<unsigned int>(attrName, idx);
      return;
    case GL_UNSIGNED_INT_VEC2:
      blockLayoutPtr->addUniformAttrWithOffset<unsigned int, 2>(attrName, idx);
      return;
    case GL_UNSIGNED_INT_VEC3:
      blockLayoutPtr->addUniformAttrWithOffset<unsigned int, 3>(attrName, idx);
      return;
    case GL_UNSIGNED_INT_VEC4:
      blockLayoutPtr->addUniformAttrWithOffset<unsigned int, 4>(attrName, idx);
      return;

    case GL_INT:
      blockLayoutPtr->addUniformAttrWithOffset<int>(attrName, idx);
      return;
    case GL_INT_VEC2:
      blockLayoutPtr->addUniformAttrWithOffset<int, 2>(attrName, idx);
      return;
    case GL_INT_VEC3:
      blockLayoutPtr->addUniformAttrWithOffset<int, 3>(attrName, idx);
      return;
    case GL_INT_VEC4:
      blockLayoutPtr->addUniformAttrWithOffset<int, 4>(attrName, idx);
      return;

    case GL_FLOAT:
      blockLayoutPtr->addUniformAttrWithOffset<float>(attrName, idx);
      return;
    case GL_FLOAT_VEC2:
      blockLayoutPtr->addUniformAttrWithOffset<float, 2>(attrName, idx);
      return;
    case GL_FLOAT_VEC3:
      blockLayoutPtr->addUniformAttrWithOffset<float, 3>(attrName, idx);
      return;
    case GL_FLOAT_VEC4:
      blockLayoutPtr->addUniformAttrWithOffset<float, 4>(attrName, idx);
      return;
    case GL_FLOAT_MAT3x2:
      blockLayoutPtr->addUniformAttrWithOffset<float, 6>(attrName, idx);
      return;

    case GL_DOUBLE:
      blockLayoutPtr->addUniformAttrWithOffset<double>(attrName, idx);
      return;
    case GL_DOUBLE_VEC2:
      blockLayoutPtr->addUniformAttrWithOffset<double, 2>(attrName, idx);
      return;
    case GL_DOUBLE_VEC3:
      blockLayoutPtr->addUniformAttrWithOffset<double, 3>(attrName, idx);
      return;
    case GL_DOUBLE_VEC4:
      blockLayoutPtr->addUniformAttrWithOffset<double, 4>(attrName, idx);
      return;
    case GL_DOUBLE_MAT3x2:
      blockLayoutPtr->addUniformAttrWithOffset<double, 6>(attrName, idx);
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

std::unique_ptr<UniformAttrInfo> createUniformAttrInfoPtr(const GLenum type,
                                                          const GLint size,
                                                          const GLuint location) {
  switch (type) {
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
