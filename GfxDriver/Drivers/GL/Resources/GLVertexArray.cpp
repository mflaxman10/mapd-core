#include "GLVertexArray.h"
#include "../GLResourceManager.h"
#include "../OpenGLContext.h"
#include "GLIndexBuffer.h"
#include "GLVertexBuffer.h"

#include "Utils.h"

using namespace gl;

namespace GfxDriver {
namespace GL {

GLVertexArray::GLVertexArray(const DeviceContext& device_ctx)
    : Resource(device_ctx, ResourceType::kVertexArray)
    , vao_(0)
    , dirty_(false)
    , bound_ibo_(nullptr) {
  initResource();
}

GLVertexArray::GLVertexArray(
    const DeviceContext& device_ctx,
    const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
    GLIndexBuffer* ibo)
    : GLVertexArray(device_ctx) {
  initialize(vbo_layout_attr_to_shader_attr_map, ibo);
}

GLVertexArray::GLVertexArray(const DeviceContext& device_ctx,
                             const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
                             const VboLayoutAttrToShaderAttrMap& instances_attr_map,
                             const uint32_t num_instances_per_attr,
                             GLIndexBuffer* instanced_ibo)
    : GLVertexArray(device_ctx) {
  initialize(
      instanced_attr_map, instances_attr_map, num_instances_per_attr, instanced_ibo);
}

GLVertexArray::~GLVertexArray() {
  cleanupResource();
}

void GLVertexArray::initResource() {
  if (!vao_) {
    MAPD_CHECK_GL_ERROR(glGenVertexArrays(1, &vao_));
  }

  // NOTE: not setting usable yet. It should be set as usable
  // when vertex attributes are added/enabled.
}

void GLVertexArray::cleanupResourceBase() {
  if (vao_) {
    MAPD_CHECK_GL_ERROR(glDeleteVertexArrays(1, &vao_));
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
  GLBufferLayoutShPtr layout_to_use;
  for (auto& used_vbo : used_vbos_) {
    std::vector<std::pair<GLBufferLayoutShPtr, GLBufferLayoutShPtr>> buffer_replacements;
    auto vbo = used_vbo.second.vbo;
    if (!vbo) {
      THROW_RUNTIME_EX("A vbo used by vertex array " +
                       std::to_string(getResourceHandle()) +
                       " has been removed. The vertex array is now unusable. The vertex "
                       "array will need to be re-initialized to be usable.");

      setUnusable();
      break;
    }

    for (auto& bound_layout_data : used_vbo.second.layouts) {
      if (!vbo->hasBufferLayout(bound_layout_data.first)) {
        layout_to_use = vbo->getBufferLayoutAtOffset(bound_layout_data.second.second);
        if (!layout_to_use || *layout_to_use != *bound_layout_data.first) {
          THROW_RUNTIME_EX(
              "A buffer layout that is used by vertex array " +
              ::GfxDriver::to_string(getUniqueResourceId()) +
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

      layout_data = vbo->getBufferLayoutData(layout_to_use);
      if (layout_data.second != bound_layout_data.second.second) {
        THROW_RUNTIME_EX(
            "A buffer layout used by vertex array " +
            ::GfxDriver::to_string(getUniqueResourceId()) +
            " has had its offset changed. The vertex array is now "
            "unusable. The vertex array will need to be re-initialized to be usable.");

        setUnusable();
        break;
      }

      if (layout_data.first != bound_layout_data.second.first) {
        auto num_verts = vbo->numVertices(layout_to_use);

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

bool GLVertexArray::usesVbo(const GLVertexBuffer* vbo,
                            const GLBufferLayoutShPtr& layout) const {
  auto itr = used_vbos_.find(vbo);
  if (itr != used_vbos_.end() && itr->second.vbo != nullptr) {
    if (!layout) {
      return true;
    }

    return (itr->second.layouts.find(layout) != itr->second.layouts.end());
  }
  return false;
}

bool GLVertexArray::usesIbo(const GLIndexBuffer* ibo) const {
  if (bound_ibo_ == nullptr) {
    return false;
  }
  return bound_ibo_ == ibo;
}

uint32_t GLVertexArray::numIndices() const {
  return (bound_ibo_ ? bound_ibo_->numItems() : 0);
}

void GLVertexArray::setVboLayoutAttrs(const Shader& shader,
                                      const VboAndLayoutPair& vbo_layout,
                                      const VboAttrToShaderAttrList& attr_pairs,
                                      const uint32_t num_instances_per_attr) {
  CHECK(vbo_layout.first->getType() == BufferType::kVertexBuffer);
  auto vbo = static_cast<GLVertexBuffer*>(vbo_layout.first);
  auto layout = vbo_layout.second;
  RUNTIME_EX_ASSERT(
      vbo_layout.second != nullptr || vbo->getNumBufferLayouts() == 1,
      "Cannot initialize vertex array - the vbo must have exactly 1 layout attached, but "
      "it has " +
          std::to_string(vbo->getNumBufferLayouts()) + " buffer layouts");

  if (layout == nullptr) {
    layout = vbo->getBufferLayoutAtIndex(0);
  }

  if (!attr_pairs.size()) {
    // going to attempt to add all attributes in the vbo's layout and
    // assuming that the name of the vbo attribute is the same name/type
    // as the vertex attr in the shader.
    vbo->_bindToShaderInternal(shader, layout, "", "", num_instances_per_attr);
  } else {
    for (auto& attr_pair : attr_pairs) {
      vbo->_bindToShaderInternal(
          shader, layout, attr_pair.first, attr_pair.second, num_instances_per_attr);
    }
  }

  addVertexBuffer(vbo, layout, num_instances_per_attr > 0);

  bound_vbo_.first = vbo_layout.first;
  bound_vbo_.second = layout;
}

std::tuple<const Shader*, GLint, GLint, GLint> GLVertexArray::preInitialize() {
  auto shader = getOpenGLContext(this).getBoundShader();
  RUNTIME_EX_ASSERT(shader,
                    "Cannot initialize vertex array object. A shader needs to be bound "
                    "to the renderer for vertex "
                    "array initialization.");

  clearCaches();

  GLint curr_vao, curr_vbo, curr_ibo;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &curr_vao));
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &curr_vbo));
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &curr_ibo));

  MAPD_CHECK_GL_ERROR(glBindVertexArray(vao_));

  return std::make_tuple(shader, curr_vao, curr_vbo, curr_ibo);
}

void GLVertexArray::postInitialize(GLIndexBuffer* ibo,
                                   GLint curr_vao,
                                   GLint curr_vbo,
                                   GLint curr_ibo) {
  if (ibo) {
    MAPD_CHECK_GL_ERROR(glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo->getResourceHandle()));
  }
  bound_ibo_ = ibo;

  if (curr_vao != static_cast<GLint>(vao_)) {
    MAPD_CHECK_GL_ERROR(glBindVertexArray(curr_vao));
  }

  MAPD_CHECK_GL_ERROR(glBindBuffer(GL_ARRAY_BUFFER, curr_vbo));
  MAPD_CHECK_GL_ERROR(glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, curr_ibo));

  setUsable();
}

void GLVertexArray::initialize(
    const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
    GLIndexBuffer* ibo) {
  auto pre_init_data = preInitialize();
  auto shader = std::get<0>(pre_init_data);

  for (auto& item : vbo_layout_attr_to_shader_attr_map) {
    setVboLayoutAttrs(*shader, item.first, item.second);
  }

  postInitialize(ibo,
                 std::get<1>(pre_init_data),
                 std::get<2>(pre_init_data),
                 std::get<3>(pre_init_data));
  clearDirtyFlag();
}

void GLVertexArray::initialize(const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
                               const VboLayoutAttrToShaderAttrMap& instances_attr_map,
                               const uint32_t num_instances_per_attr,
                               GLIndexBuffer* instanced_ibo) {
  auto pre_init_data = preInitialize();
  auto shader = std::get<0>(pre_init_data);

  for (auto& item : instanced_attr_map) {
    setVboLayoutAttrs(*shader, item.first, item.second);
  }

  for (auto& item : instances_attr_map) {
    setVboLayoutAttrs(*shader, item.first, item.second, num_instances_per_attr);
  }

  postInitialize(instanced_ibo,
                 std::get<1>(pre_init_data),
                 std::get<2>(pre_init_data),
                 std::get<3>(pre_init_data));
  clearDirtyFlag();
}

void GLVertexArray::addVertexBuffer(GLVertexBuffer* vbo,
                                    const GLBufferLayoutShPtr& layout,
                                    const bool is_instances_buffer) {
  auto itr = used_vbos_.find(vbo);
  auto data = vbo->getBufferLayoutData(layout);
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

  auto num_vbo_vertices = vbo->numVertices(layout);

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
  for (auto& vboInfo : used_vbos_) {
    auto vboPtr = vboInfo.second.vbo;
    if (vboPtr) {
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

  GLVertexBuffer* vbo = nullptr;

  std::vector<const GLVertexBuffer*> vbos_to_delete;
  for (auto& used_vbo : used_vbos_) {
    vbo = used_vbo.second.vbo;
    if (vbo) {
      for (auto& layoutData : used_vbo.second.layouts) {
        num_vbo_vertices = vbo->numVertices(layoutData.first);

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
}  // namespace GfxDriver
