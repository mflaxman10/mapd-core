#pragma once

#include <memory>
#include <set>
#include <string>
#include <unordered_map>

#include <glbinding/gl/enum.h>
#include <glbinding/gl/types.h>

#include "GfxDriver/Drivers/GL/Resources/Enums.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"

namespace GfxDriver {
namespace GL {

struct UniformAttrInfo {
  gl::GLenum type;
  gl::GLint size;
  gl::GLuint location;

  UniformAttrInfo(const gl::GLenum t, const gl::GLint s, const gl::GLuint l)
      : type(t), size(s), location(l) {}
  virtual ~UniformAttrInfo() {}
};

struct UniformSamplerAttr : UniformAttrInfo {
  UniformSamplerAttr(const gl::GLenum t,
                     const gl::GLint s,
                     const gl::GLuint l,
                     const gl::GLenum target);

  void setAttr(const void* data, const gl::GLint data_size);
  gl::GLenum setTexImgUnit(const gl::GLenum img_unit, const int num_elems = -1);

  gl::GLenum target;
  gl::GLenum start_img_unit;
};

struct UniformImageLoadStoreAttr : UniformAttrInfo {
  UniformImageLoadStoreAttr(const gl::GLenum t,
                            const gl::GLint s,
                            const gl::GLuint l,
                            const gl::GLenum format);

  void setAttr(const void* data,
               const gl::GLint attr_size,
               const bool layered,
               const int layer_idx);
  void setImgUnit(const gl::GLint img_unit, const gl::GLint attr_size);

  gl::GLenum format;
  gl::GLint start_img_unit;
};

std::unique_ptr<UniformAttrInfo> createUniformAttrInfoPtr(const gl::GLenum type,
                                                          const gl::GLint size,
                                                          const gl::GLuint location);

}  // namespace GL
}  // namespace GfxDriver
