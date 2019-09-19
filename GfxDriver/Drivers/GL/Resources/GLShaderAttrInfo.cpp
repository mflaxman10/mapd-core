#include "GfxDriver/Drivers/GL/Resources/GLShaderAttrInfo.h"

#include <iostream>

#include <glbinding-aux/types_to_string.h>

#include "GfxDriver/Drivers/GL/GLResourceManager.h"
#include "GfxDriver/Drivers/GL/MapDGL.h"

using namespace gl;

namespace GfxDriver {
namespace GL {

UniformSamplerAttr::UniformSamplerAttr(const GLenum t,
                                       const GLint s,
                                       const GLuint l,
                                       const GLenum target)
    : UniformAttrInfo(t, s, l), target(target), start_img_unit(GL_ZERO) {}

void UniformSamplerAttr::setAttr(const void* data, const GLint attr_size) {
  CHECK(attr_size <= size);

  // TODO(croot): throw an warning for 2 samplers bound to the same texture unit?
  RUNTIME_EX_ASSERT(
      static_cast<unsigned int>(start_img_unit) >= static_cast<unsigned int>(GL_TEXTURE0),
      "Uniform sampler2d has not been properly initialized with a texture image unit.");

  // NOTE: callers of this function will need to update the state to match the
  // texture bind that is done here.
  const GLuint* texture_ids = static_cast<const GLuint*>(data);

  for (int i = 0; i < attr_size; ++i) {
    // TODO(croot): should I always set the binding point?
    // i.e. glUniform1i(location, startTexImgUnit + i);
    // or will doing that once always keep it set for the shader?
    auto tex_unit = static_cast<GLenum>(static_cast<int>(start_img_unit) + i);
    MAPD_CHECK_GL_ERROR(glActiveTexture(tex_unit));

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
        glBindTextureUnit(static_cast<int>(tex_unit) - static_cast<int>(GL_TEXTURE0), 0));

    // now bind the texture to the active texture unit
    MAPD_CHECK_GL_ERROR(glBindTexture(target, texture_ids[i]));
  }
}

GLenum UniformSamplerAttr::setTexImgUnit(const GLenum img_unit, const int num_elems) {
  GLint max_tex_img_units;
  MAPD_CHECK_GL_ERROR(
      glGetIntegerv(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, &max_tex_img_units));

  const int size_to_use = (num_elems >= 0 ? std::min(num_elems, size) : size);
  CHECK_GT(size_to_use, 0);

  RUNTIME_EX_ASSERT(
      img_unit >= GL_TEXTURE0 && img_unit + size <= GL_TEXTURE0 + max_tex_img_units,
      "Invalid start texture image unit set for uniform sampler attr. Start texture "
      "image unit: " +
          std::to_string(static_cast<int>(img_unit)) + " + number of samplers: " +
          std::to_string(size) + " is not in the texture image unit range: [" +
          std::to_string(static_cast<int>(GL_TEXTURE0)) + ", " +
          std::to_string(static_cast<int>(GL_TEXTURE0) + max_tex_img_units) + "]");

  GLint last_used_unit = static_cast<int>(img_unit);
  std::vector<GLint> used_img_units(size_to_use);
  std::generate(used_img_units.begin(), used_img_units.end(), [&last_used_unit] {
    return last_used_unit++ - static_cast<int>(GL_TEXTURE0);
  });

  // TODO(croot): use glBindTextures​(GLuint first​, GLsizei count​, const GLuint
  // *textures​) instead as described here:
  // https://www.opengl.org/wiki/Sampler_(GLSL)#Multibind_and_textures
  MAPD_CHECK_GL_ERROR(glUniform1iv(location, size_to_use, &used_img_units[0]));

  start_img_unit = img_unit;
  return static_cast<GLenum>(used_img_units.back() + static_cast<int>(GL_TEXTURE0));
}

UniformImageLoadStoreAttr::UniformImageLoadStoreAttr(const GLenum t,
                                                     const GLint s,
                                                     const GLuint l,
                                                     const GLenum format)
    : UniformAttrInfo(t, s, l), format(format), start_img_unit(0) {}

void UniformImageLoadStoreAttr::setAttr(const void* data,
                                        const GLint attr_size,
                                        const bool layered,
                                        const int layerIdx) {
  CHECK(attr_size <= size);

  const GLuint* textureIds = static_cast<const GLuint*>(data);
  for (int i = 0; i < attr_size; ++i) {
    // TODO(croot): should I always set the binding point?
    // i.e. glUniform1i(location, startImgUnit + i);
    // or will doing that once always keep it set for the shader?

    // TODO(croot): support mipmaps
    MAPD_CHECK_GL_ERROR(glBindImageTexture(
        start_img_unit + i, textureIds[i], 0, layered, layerIdx, GL_READ_WRITE, format));
  }
}

void UniformImageLoadStoreAttr::setImgUnit(const GLint img_unit, const GLint attr_size) {
  // TODO(croot): check the max number of image units in the shader stage?
  // i.e. glGetIntegerv(GL_MAX_VERTEX_IMAGE_UNIFORMS, ...)
  // See: https://www.opengl.org/wiki/Image_Load_Store#Images_in_the_context

  CHECK(attr_size <= size);

  GLint max_img_units;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_MAX_IMAGE_UNITS, &max_img_units));

  RUNTIME_EX_ASSERT(
      img_unit >= 0 && img_unit + size <= max_img_units,
      "Invalid start image unit set for uniform image load store attr. Start image "
      "unit: " +
          std::to_string(img_unit) +
          " + number of image load stores in attr: " + std::to_string(size) +
          " is not in the image unit range: [0, " + std::to_string(max_img_units) + "]");

  for (int i = 0; i < attr_size; ++i) {
    // TODO(croot): use glBindTextures​(GLuint first​, GLsizei count​, const GLuint
    // *textures​) instead as described here:
    // https://www.opengl.org/wiki/Sampler_(GLSL)#Multibind_and_textures
    MAPD_CHECK_GL_ERROR(glUniform1i(location, img_unit + i));
  }

  start_img_unit = img_unit;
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
      return std::make_unique<UniformImageLoadStoreAttr>(type, size, location, GL_R32I);
    case GL_INT_SAMPLER_2D_ARRAY:
      return std::make_unique<UniformSamplerAttr>(
          type, size, location, GL_TEXTURE_2D_ARRAY);
    case GL_INT_IMAGE_2D_ARRAY:
      // TODO(croot): need to un-hardcode the GL_RG32I/GL_READ_WRITE/multisample/binding
      // attrs
      return std::make_unique<UniformImageLoadStoreAttr>(type, size, location, GL_R32I);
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
      return std::make_unique<UniformImageLoadStoreAttr>(type, size, location, GL_R32UI);
    case GL_UNSIGNED_INT_SAMPLER_2D_ARRAY:
      return std::make_unique<UniformSamplerAttr>(
          type, size, location, GL_TEXTURE_2D_ARRAY);
    case GL_UNSIGNED_INT_IMAGE_2D_ARRAY:
      // TODO(croot): need to un-hardcode the GL_RG32UI/GL_READ_WRITE/multisample/binding
      // attrs
      return std::make_unique<UniformImageLoadStoreAttr>(type, size, location, GL_R32UI);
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
