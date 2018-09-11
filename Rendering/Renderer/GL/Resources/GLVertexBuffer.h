#ifndef RENDERING_GL_RESOURCES_GLVERTEXBUFFER_H_
#define RENDERING_GL_RESOURCES_GLVERTEXBUFFER_H_

#include "GLBufferLayout.h"
#include "GLLayoutBuffer.h"
#include "GLVertexArrayResource.h"
#include "Types.h"

namespace Rendering {
namespace GL {
namespace Resources {

class GLVertexBuffer : public GLVertexArrayResource<const GLBufferLayoutShPtr&>,
                       public GLLayoutBuffer<GLBaseBufferLayout> {
 public:
  ~GLVertexBuffer();

  uint32_t numVertices(const GLBufferLayoutShPtr& layoutPtr = nullptr) const;

  void create(void* data,
              const uint64_t numBytes,
              const GLBufferLayoutShPtr& layoutPtr = nullptr) final;
  void updateSubData(void* data,
                     const uint64_t numBytes,
                     const uint64_t offsetBytes,
                     const GLBufferLayoutShPtr& layoutPtr = nullptr) final;

 private:
  explicit GLVertexBuffer(const RendererWkPtr& rendererPtr,
                          BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
                          BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);

  explicit GLVertexBuffer(const RendererWkPtr& rendererPtr,
                          uint64_t numBytes,
                          BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
                          BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);

  void _makeEmpty() final;

  void _bindToShaderInternal(GLShader* activeShader,
                             const GLBufferLayoutShPtr& layoutPtr = nullptr,
                             const std::string& attr = "",
                             const std::string& shaderAttr = "",
                             const uint32_t numInstancesPerAttr = 0);

  void _layoutAddedCB(const BoundLayoutData& layoutData) final {}
  void _layoutUpdatedCB(const BoundLayoutData& preUpdateLayoutData,
                        const BoundLayoutData& postUpdateLayoutData) final {
    _markVertexArraysDirty(preUpdateLayoutData.layoutPtr);
  }
  void _layoutReplacedCB(const BoundLayoutData& replacedLayoutData,
                         const BoundLayoutData& replacementLayoutData) final {
    _markVertexArraysDirty(replacedLayoutData.layoutPtr);
  }
  void _layoutDeletedCB(const BoundLayoutData& layoutData) final {
    _markVertexArraysDirty(layoutData.layoutPtr);
  }
  void _allLayoutsDeletedCB() final { _markVertexArraysDirty(nullptr); }

  bool _doesVaoUseThisResource(const GLVertexArrayShPtr& vao,
                               const GLBufferLayoutShPtr& layout) final;
  bool _doesVaoReferenceThisResource(const GLVertexArrayShPtr& vao) final;
  void _setVaoDirtyFlag(GLVertexArrayShPtr& vao, const bool dirtyFlag) final;

  friend class ::Rendering::GL::GLResourceManager;
  friend class ::Rendering::GL::Resources::GLVertexArray;
};

}  // namespace Resources
}  // namespace GL
}  // namespace Rendering

#endif  // RENDERING_GL_RESOURCES_GLVERTEXBUFFER_H_
