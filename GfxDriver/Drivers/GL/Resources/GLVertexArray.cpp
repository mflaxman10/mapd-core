#include "GfxDriver/Drivers/GL/Resources/GLVertexArray.h"

#include <glbinding/gl/functions.h>

#include "GfxDriver/Drivers/GL/CheckGLError.h"
#include "GfxDriver/Drivers/GL/GLResourceManager.h"
#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Drivers/GL/Resources/Utils.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Resources/Buffer.h"
#include "GfxDriver/Resources/IndexBuffer.h"
#include "GfxDriver/Resources/VertexBuffer.h"

namespace gfx {
namespace GL {

GLVertexArray::GLVertexArray(const DeviceContext& device_ctx,
                             std::string_view resource_tracking_string)
    : Resource(device_ctx, resource_tracking_string, ResourceType::kVertexArray)
    , vao_(0)
    , dirty_(false)
    , bound_ibo_(nullptr) {
  initResource();
}

GLVertexArray::GLVertexArray(const DeviceContext& device_ctx,
                             std::string_view resource_tracking_string,
                             const Material& material,
                             const PrimitiveAssemblyAttrInfo& attr_info,
                             const IndexBuffer* ibo)
    : GLVertexArray(device_ctx, resource_tracking_string) {
  auto [curr_vao, curr_vbo, curr_ibo] = preInitialize();
  setVboLayoutAttrs(material, attr_info);
  postInitialize(ibo, curr_vao, curr_vbo, curr_ibo);
  clearDirtyFlag();
}

GLVertexArray::GLVertexArray(const DeviceContext& device_ctx,
                             std::string_view resource_tracking_string,
                             const Material& material,
                             const PrimitiveAssemblyAttrInfo& instanced_attr_info,
                             const PrimitiveAssemblyAttrInfo& instances_attr_info,
                             const uint32_t num_instances_per_attr,
                             const IndexBuffer* instanced_ibo)
    : GLVertexArray(device_ctx, resource_tracking_string) {
  auto [curr_vao, curr_vbo, curr_ibo] = preInitialize();
  setVboLayoutAttrs(material, instanced_attr_info);
  setVboLayoutAttrs(material, instances_attr_info, num_instances_per_attr);
  postInitialize(instanced_ibo, curr_vao, curr_vbo, curr_ibo);
  clearDirtyFlag();
}

GLVertexArray::~GLVertexArray() {
  cleanupResource();
}

void GLVertexArray::initResource() {
  if (!vao_) {
    CHECK_GL_ERROR(gl::glGenVertexArrays(1, &vao_));
  }
}

void GLVertexArray::cleanupResourceBase() {
  if (vao_) {
    CHECK_GL_ERROR(gl::glDeleteVertexArrays(1, &vao_));
  }
  makeEmpty();
}

void GLVertexArray::makeEmpty() {
  vao_ = 0;
  clearCaches();
}

void GLVertexArray::clearCaches() {
  removeAllBufferRsrcs();

  num_vertices_cache_.clear();
  num_instances_cache_.clear();

  bound_vbo_.first = nullptr;
  bound_vbo_.second.reset();

  bound_ibo_ = nullptr;
}

void GLVertexArray::validateBuffers() {
  if (!dirty_) {
    return;
  }

  bool sync = false;
  std::pair<size_t, size_t> layout_data;
  BufferLayoutShPtr layout_to_use;
  for (auto& used_vbo : used_vbos_) {
    std::vector<std::pair<BufferLayoutShPtr, BufferLayoutShPtr>> buffer_replacements;
    auto const* vbo = used_vbo.second.vbo;
    if (!vbo) {
      THROW_RUNTIME_EX("A vbo used by vertex array " +
                       std::to_string(getResourceHandle()) +
                       " has been removed. The vertex array is now unusable. The vertex "
                       "array will need to be re-initialized to be usable.");

      setUnusable();
      break;
    }

    for (auto& bound_layout_data : used_vbo.second.layouts) {
      if (!vbo->getLayoutManager().hasBufferLayout(bound_layout_data.first)) {
        layout_to_use = vbo->getLayoutManager().getBufferLayoutAtOffset(
            bound_layout_data.second.second);
        if (!layout_to_use || *layout_to_use != *bound_layout_data.first) {
          THROW_RUNTIME_EX(
              "A buffer layout that is used by vertex array " +
              ::gfx::to_string(getUniqueResourceId()) +
              " is no longer attached to the vertex buffer associated with it. The "
              "vertex array is now "
              "unusable. The vertex array will need to be re-initialized to be usable.");

          setUnusable();
          break;
        }
        buffer_replacements.emplace_back(
            std::make_pair(bound_layout_data.first, layout_to_use));
      } else {
        layout_to_use = bound_layout_data.first;
      }

      layout_data = vbo->getLayoutManager().getBufferLayoutData(layout_to_use);
      if (layout_data.second != bound_layout_data.second.second) {
        THROW_RUNTIME_EX(
            "A buffer layout used by vertex array " +
            ::gfx::to_string(getUniqueResourceId()) +
            " has had its offset changed. The vertex array is now "
            "unusable. The vertex array will need to be re-initialized to be usable.");

        setUnusable();
        break;
      }

      if (layout_data.first != bound_layout_data.second.first) {
        auto num_verts = vbo->getLayoutManager().numItems(layout_to_use);

        // TODO(croot): these lock() calls can probably be improved by instead
        // doing owner_less calls as the lock call constructs a new object
        if (used_vbo.second.is_instances_vbo) {
          if (num_instances_cache_.equals(vbo, bound_layout_data.first)) {
            if (num_verts < num_instances_cache_.count) {
              num_instances_cache_.count = num_verts;
            } else {
              sync = true;
            }
            num_instances_cache_.setLayout(layout_to_use);
          } else if (num_verts < num_instances_cache_.count) {
            num_instances_cache_.set(num_verts, vbo, layout_to_use);
          }
        } else {
          if (num_vertices_cache_.equals(vbo, bound_layout_data.first)) {
            if (num_verts < num_vertices_cache_.count) {
              num_vertices_cache_.count = num_verts;
            } else {
              sync = true;
            }
            num_vertices_cache_.setLayout(layout_to_use);
          } else if (num_verts < num_vertices_cache_.count) {
            num_vertices_cache_.set(num_verts, vbo, layout_to_use);
          }
        }

        bound_layout_data.second.first = layout_data.first;
      }
    }

    for (auto replace_pair : buffer_replacements) {
      auto itr = used_vbo.second.layouts.find(replace_pair.first);
      used_vbo.second.layouts.emplace(replace_pair.second, itr->second);
      used_vbo.second.layouts.erase(itr);
    }
  }

  if (sync) {
    syncWithVBOs();
  }

  clearDirtyFlag();
}

bool GLVertexArray::usesVbo(const VertexBuffer* vbo,
                            const BufferLayoutShPtr& layout) const {
  auto itr = used_vbos_.find(vbo);
  if (itr != used_vbos_.end() && itr->second.vbo != nullptr) {
    if (!layout) {
      return true;
    }

    return (itr->second.layouts.find(layout) != itr->second.layouts.end());
  }
  return false;
}

bool GLVertexArray::usesIbo(const IndexBuffer* ibo) const {
  if (bound_ibo_ == nullptr) {
    return false;
  }
  return bound_ibo_ == ibo;
}

uint32_t GLVertexArray::numIndices() const {
  return (bound_ibo_ ? bound_ibo_->numItems() : 0);
}

void GLVertexArray::setVboLayoutAttrs(const Material& material,
                                      const PrimitiveAssemblyAttrInfo& attr_info,
                                      const uint32_t num_instances_per_attr) {
  // empty?
  if (!attr_info.vbo_and_layout.first || attr_info.attr_pairs.empty()) {
    return;
  }

  // validate VBO
  auto const* vbo = static_cast<const VertexBuffer*>(attr_info.vbo_and_layout.first);
  CHECK(vbo->getType() == BufferType::kVertexBuffer);

  // get the layout
  // if one is not passed in, just use the first one the LM knows about
  // this will be the case in embedded-data mode
  auto layout = attr_info.vbo_and_layout.second;
  if (layout == nullptr) {
    layout = vbo->getLayoutManager().getBufferLayoutAtIndex(0);
  }
  CHECK(layout);

  // get the layout details
  auto layout_data = vbo->getLayoutManager().getBufferLayoutDataToUse(
      layout, "Cannot bind vertex buffer to shader. ");

  // get handle of VBO we're working with
  auto vbo_handle = vbo->getResourceHandle();
  CHECK(vbo_handle);

  // bind this VBO
  CHECK_GL_ERROR(gl::glBindBuffer(gl::GL_ARRAY_BUFFER, vbo_handle));

  // lambda for the layout to call for each attribute
  auto bind_attribute = [&](gfx::BaseTypeGLSL* attr_type,
                            uint32_t location,
                            uint64_t stride,
                            uint64_t attr_offset_bytes,
                            uint32_t num_instances) {
    uint64_t offset = attr_offset_bytes + layout_data.offset_bytes;
    auto base_type = attr_type->baseType();
    switch (base_type) {
      case BufferAttrType::kDouble:
        CHECK_GL_ERROR(gl::glVertexAttribLPointer(location,
                                                  attr_type->numComponents(),
                                                  gl::GL_DOUBLE,
                                                  stride,
                                                  BUFFER_OFFSET(offset)));
        break;
      case BufferAttrType::kInt64:
        CHECK_GL_ERROR(gl::glVertexAttribLPointer(location,
                                                  attr_type->numComponents(),
                                                  gl::GL_INT64_ARB,
                                                  stride,
                                                  BUFFER_OFFSET(offset)));
        break;
      case BufferAttrType::kUint64:
        CHECK_GL_ERROR(gl::glVertexAttribLPointer(location,
                                                  attr_type->numComponents(),
                                                  gl::GL_UNSIGNED_INT64_ARB,
                                                  stride,
                                                  BUFFER_OFFSET(offset)));
        break;
      case BufferAttrType::kInt:
        CHECK_GL_ERROR(gl::glVertexAttribIPointer(location,
                                                  attr_type->numComponents(),
                                                  gl::GL_INT,
                                                  stride,
                                                  BUFFER_OFFSET(offset)));
        break;
      case BufferAttrType::kUint:
        CHECK_GL_ERROR(gl::glVertexAttribIPointer(location,
                                                  attr_type->numComponents(),
                                                  gl::GL_UNSIGNED_INT,
                                                  stride,
                                                  BUFFER_OFFSET(offset)));
        break;
      case BufferAttrType::kFloat:
        CHECK_GL_ERROR(gl::glVertexAttribPointer(location,
                                                 attr_type->numComponents(),
                                                 gl::GL_FLOAT,
                                                 gl::GL_FALSE,
                                                 stride,
                                                 BUFFER_OFFSET(offset)));
        break;
      default:
        CHECK(false);
    }
    CHECK_GL_ERROR(gl::glEnableVertexAttribArray(location));
    if (num_instances) {
      CHECK_GL_ERROR(gl::glVertexAttribDivisor(location, num_instances));
    }
  };

  // tell the layout to process the attributes using the above lambda
  for (auto const& attr_pair : attr_info.attr_pairs) {
    layout_data.layout->bindToMaterial(bind_attribute,
                                       material,
                                       layout_data.used_bytes,
                                       attr_pair.first,
                                       attr_pair.second,
                                       num_instances_per_attr);
  }

  // register this VBO as in use by this VAO
  addVertexBuffer(vbo, layout, num_instances_per_attr > 0);

  // register that this VBO is bound
  bound_vbo_.first = vbo;
  bound_vbo_.second = layout;
}

std::tuple<gl::GLint, gl::GLint, gl::GLint> GLVertexArray::preInitialize() {
  clearCaches();

  gl::GLint curr_vao, curr_vbo, curr_ibo;
  CHECK_GL_ERROR(gl::glGetIntegerv(gl::GL_VERTEX_ARRAY_BINDING, &curr_vao));
  CHECK_GL_ERROR(gl::glGetIntegerv(gl::GL_ARRAY_BUFFER_BINDING, &curr_vbo));
  CHECK_GL_ERROR(gl::glGetIntegerv(gl::GL_ELEMENT_ARRAY_BUFFER_BINDING, &curr_ibo));

  CHECK_GL_ERROR(gl::glBindVertexArray(vao_));

  return std::make_tuple(curr_vao, curr_vbo, curr_ibo);
}

void GLVertexArray::postInitialize(const IndexBuffer* ibo,
                                   gl::GLint curr_vao,
                                   gl::GLint curr_vbo,
                                   gl::GLint curr_ibo) {
  if (ibo) {
    CHECK_GL_ERROR(
        gl::glBindBuffer(gl::GL_ELEMENT_ARRAY_BUFFER, ibo->getResourceHandle()));
  }
  bound_ibo_ = ibo;

  if (curr_vao != static_cast<gl::GLint>(vao_)) {
    CHECK_GL_ERROR(gl::glBindVertexArray(curr_vao));
  }

  CHECK_GL_ERROR(gl::glBindBuffer(gl::GL_ARRAY_BUFFER, curr_vbo));
  CHECK_GL_ERROR(gl::glBindBuffer(gl::GL_ELEMENT_ARRAY_BUFFER, curr_ibo));

  setUsable();
}

void GLVertexArray::addVertexBuffer(const VertexBuffer* vbo,
                                    const BufferLayoutShPtr& layout,
                                    const bool is_instances_buffer) {
  auto itr = used_vbos_.find(vbo);
  auto data = vbo->getLayoutManager().getBufferLayoutData(layout);
  if (itr != used_vbos_.end()) {
    CHECK(itr->second.vbo != nullptr);
    CHECK(is_instances_buffer == itr->second.is_instances_vbo);
    itr->second.layouts.insert({layout, std::move(data)});
  } else {
    auto emplacertn = used_vbos_.emplace(
        std::piecewise_construct, std::forward_as_tuple(vbo), std::forward_as_tuple());
    CHECK(emplacertn.second);
    emplacertn.first->second.vbo = vbo;
    emplacertn.first->second.layouts.insert({layout, std::move(data)});
    emplacertn.first->second.is_instances_vbo = is_instances_buffer;
  }

  auto num_vbo_vertices = vbo->getLayoutManager().numItems(layout);

  if (is_instances_buffer) {
    if (num_instances_cache_.isEmpty() || num_vbo_vertices < num_instances_cache_.count) {
      num_instances_cache_.set(num_vbo_vertices, vbo, layout);
    }
  } else {
    if (num_vertices_cache_.isEmpty() || num_vbo_vertices < num_vertices_cache_.count) {
      num_vertices_cache_.set(num_vbo_vertices, vbo, layout);
    }
  }
}

void GLVertexArray::removeAllBufferRsrcs() {
  for (auto const& used_vbo : used_vbos_) {
    if (used_vbo.second.vbo) {
      setDirtyFlag();
    }
  }
  used_vbos_.clear();
  if (bound_ibo_) {
    setDirtyFlag();
  }
  bound_ibo_ = nullptr;
}

void GLVertexArray::syncWithVBOs() {
  // TODO(croot): We currently don't maintain any synchronization
  // when VBOs change under the hood. This function needs to be
  // called to make sure the VAO stays up-to-date with the vbos
  // it uses. This is kinda ugly. We may want to keep a pointer
  // in the vbo to update any attached VAOs on the fly. That or
  // remove the # of items/vertices in the vao.
  // size_t numVboItems, numVboVertices;
  size_t num_vbo_vertices = 0;

  num_vertices_cache_.clear();
  num_instances_cache_.clear();

  const VertexBuffer* vbo = nullptr;

  std::vector<const VertexBuffer*> vbos_to_delete;
  for (auto const& used_vbo : used_vbos_) {
    vbo = used_vbo.second.vbo;
    if (vbo) {
      for (auto& layoutData : used_vbo.second.layouts) {
        num_vbo_vertices = vbo->getLayoutManager().numItems(layoutData.first);

        if (used_vbo.second.is_instances_vbo) {
          if (num_instances_cache_.isEmpty() ||
              num_vbo_vertices < num_instances_cache_.count) {
            num_instances_cache_.set(num_vbo_vertices, vbo, layoutData.first);
          }
        } else {
          if (num_vertices_cache_.isEmpty() ||
              num_vbo_vertices < num_vertices_cache_.count) {
            num_vertices_cache_.set(num_vbo_vertices, vbo, layoutData.first);
          }
        }
      }
    } else {
      vbos_to_delete.push_back(used_vbo.first);
    }
  }

  for (auto vbo_to_delete : vbos_to_delete) {
    used_vbos_.erase(vbo_to_delete);
  }
}

}  // namespace GL
}  // namespace gfx
