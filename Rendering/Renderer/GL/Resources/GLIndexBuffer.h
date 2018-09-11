#ifndef RENDERING_GL_RESOURCES_GLINDEXBUFFER_H_
#define RENDERING_GL_RESOURCES_GLINDEXBUFFER_H_

#include "../TypeGL.h"
#include "GLBaseBuffer.h"
#include "GLVertexArrayResource.h"
#include "Types.h"

namespace Rendering {
namespace GL {
namespace Resources {

class GLIndexBuffer : public GLVertexArrayResource<>, public GLBaseBuffer {
 public:
  enum class IndexType {
    UNSIGNED_SHORT = static_cast<int32_t>(gl::GL_UNSIGNED_SHORT),
    UNSIGNED_INT = static_cast<int32_t>(gl::GL_UNSIGNED_INT)
  };

  ~GLIndexBuffer();

  IndexType getIndexType() const { return _indexType; }
  uint32_t numItems() const { return _numItems; }
  uint32_t getIndexTypeByteSize() const;

  void create(const void* data, uint64_t numBytes) final;
  void create(const std::vector<uint16_t>& indices);
  void create(const std::vector<uint32_t>& indices);

 private:
  explicit GLIndexBuffer(const RendererWkPtr& rendererPtr,
                         IndexType indexType = IndexType::UNSIGNED_INT,
                         BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
                         BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);

  explicit GLIndexBuffer(const RendererWkPtr& rendererPtr,
                         uint64_t numBytes,
                         IndexType indexType = IndexType::UNSIGNED_INT,
                         BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
                         BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);

  explicit GLIndexBuffer(const RendererWkPtr& rendererPtr,
                         const std::vector<uint16_t>& items,
                         BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
                         BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);

  explicit GLIndexBuffer(const RendererWkPtr& rendererPtr,
                         const std::vector<uint32_t>& items,
                         BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
                         BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);

  void _makeEmpty() final;

  IndexType _indexType;
  uint32_t _numItems;

  bool _doesVaoUseThisResource(const GLVertexArrayShPtr& vao) final;
  bool _doesVaoReferenceThisResource(const GLVertexArrayShPtr& vao) final;
  void _setVaoDirtyFlag(GLVertexArrayShPtr& vao, const bool dirtyFlag) final;

  friend class ::Rendering::GL::GLResourceManager;
};

std::string to_string(const GLIndexBuffer::IndexType value);

}  // namespace Resources
}  // namespace GL
}  // namespace Rendering

std::ostream& operator<<(std::ostream& os,
                         const Rendering::GL::Resources::GLIndexBuffer::IndexType value);

#endif  // RENDERING_GL_RESOURCES_GLINDEXBUFFER_H_
