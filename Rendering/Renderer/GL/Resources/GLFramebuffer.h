#ifndef RENDERING_GL_RESOURCES_GLFRAMEBUFFER_H_
#define RENDERING_GL_RESOURCES_GLFRAMEBUFFER_H_

#include "GLResource.h"
#include "Types.h"

#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/member.hpp>
#include <boost/multi_index/random_access_index.hpp>
#include <boost/multi_index_container.hpp>

#include <memory>
#include <unordered_map>

namespace Rendering {
namespace GL {
namespace Resources {

namespace detail {

/**
 * AttachmentContainer
 *  Class used to manage attachments of a framebuffer
 */

struct AttachmentData {
  gl::GLenum attachmentType;
  gl::GLuint attachedTextureId;
  bool active;
};

struct inorder {};

struct ChangeActive {
  ChangeActive(bool active) : active(active) {}

  void operator()(AttachmentData& data) { data.active = active; }

 private:
  bool active;
};

class AttachmentContainer {
 public:
  ~AttachmentContainer();

  bool hasAttachment(gl::GLenum attachment);
  void addTexture2dAttachment(gl::GLenum attachment, gl::GLuint tex, gl::GLenum target);
  void addRenderbufferAttachment(gl::GLenum attachment, gl::GLuint rbo);
  void removeAttachment(gl::GLenum attachment);

  void enableAllAttachments();
  void disableAllAttachments();
  void enableAttachments(const std::vector<gl::GLenum>& attachments);
  void disableAttachments(const std::vector<gl::GLenum>& attachments);
  void enableAttachment(gl::GLenum attachment);
  void disableAttachment(gl::GLenum attachment);
  void setEnabledAttachments(const std::vector<gl::GLenum>& attachments);
  void setDisabledAttachments(const std::vector<gl::GLenum>& attachments);

  std::vector<gl::GLenum> getAllAttachments() const;
  std::vector<gl::GLenum> getEnabledAttachments() const;
  std::vector<gl::GLenum> getDisabledAttachments() const;

  void enableGLAttachments();

  void clear();

  static bool isColorAttachment(gl::GLenum attachment, int maxColorAttachments);

 private:
  AttachmentContainer();

  typedef ::boost::multi_index_container<
      AttachmentData,
      ::boost::multi_index::indexed_by<
          // hashed on name
          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::
                  member<AttachmentData, gl::GLenum, &AttachmentData::attachmentType>>,

          ::boost::multi_index::random_access<::boost::multi_index::tag<inorder>>>>
      AttachmentMap;

  typedef AttachmentMap::index<inorder>::type AttachmentMap_in_order;

  bool _dirty;
  std::vector<gl::GLenum> _activeAttachments;
  AttachmentMap _attachmentMap;
  int _maxColorAttachments;

  friend class ::Rendering::GL::Resources::GLFramebuffer;
};

}  // namespace detail

typedef std::map<gl::GLenum, GLResourceShPtr> GLFramebufferAttachmentMap;

///////////////////////////////////////////////////////////////////////
/**
 * GLFramebuffer
 *  Class used for managing framebuffers for backend rendering of
 *  database queries.
 */
class GLFramebuffer : public GLResource {
 public:
  ~GLFramebuffer();

  gl::GLuint getId() const final { return _fbo; }
  gl::GLenum getTarget() const final { return gl::GL_FRAMEBUFFER; }

  size_t getWidth() const;
  size_t getHeight() const;
  size_t getNumSamples() const;

  void readPixels(gl::GLenum attachment,
                  size_t startx,
                  size_t starty,
                  size_t width,
                  size_t height,
                  gl::GLenum format,
                  gl::GLenum type,
                  gl::GLvoid* data);

  void blitToFramebuffer(GLFramebuffer& dstFbo,
                         gl::GLenum srcAttachment,
                         size_t srcX,
                         size_t srcY,
                         size_t srcWidth,
                         size_t srcHeight,
                         gl::GLenum dstAttachment,
                         size_t dstX,
                         size_t dstY,
                         size_t dstWidth,
                         size_t dstHeight,
                         gl::GLenum filter);

  void copyPixelsToBoundPixelBuffer(gl::GLenum attachment,
                                    size_t startx,
                                    size_t starty,
                                    size_t width,
                                    size_t height,
                                    size_t offsetBytes,
                                    gl::GLenum format,
                                    gl::GLenum type);

  void copyPixelsToPixelBuffer(gl::GLenum attachment,
                               size_t startx,
                               size_t starty,
                               size_t width,
                               size_t height,
                               size_t offsetBytes,
                               gl::GLenum format,
                               gl::GLenum type,
                               GLPixelBuffer2dShPtr& pbo);

  void resize(size_t width, size_t height);

  bool hasAttachment(gl::GLenum attachment);
  void enableAllAttachments();
  void disableAllAttachments();
  void enableAttachments(const std::vector<gl::GLenum>& activeAttachments);
  void disableAttachments(const std::vector<gl::GLenum>& attachmentsToDisable);
  void enableAttachment(gl::GLenum attachment);
  void disableAttachment(gl::GLenum attachment);
  void setEnabledAttachments(const std::vector<gl::GLenum>& attachments);
  void setDisabledAttachments(const std::vector<gl::GLenum>& attachments);

  std::vector<gl::GLenum> getAllAttachments() const;
  std::vector<gl::GLenum> getEnabledAttachments() const;
  std::vector<gl::GLenum> getDisabledAttachments() const;

  GLResourceShPtr getAttachmentResource(gl::GLenum attachment);

  void activateEnabledAttachmentsForDrawing();

 private:
  GLFramebuffer(const RendererWkPtr& rendererPtr,
                const GLFramebufferAttachmentMap& attachments);

  // framebuffer object id
  gl::GLuint _fbo;

  // texture buffers
  std::unordered_map<gl::GLenum, GLTexture2dShPtr> _textureBuffers;

  // render buffers
  std::unordered_map<gl::GLenum, GLRenderbufferShPtr> _renderBuffers;

  // attachment manager
  detail::AttachmentContainer _attachmentManager;

  void _initResource(const GLFramebufferAttachmentMap& attachments);
  void _cleanupResource() final;
  void _makeEmpty() final;

  // void bindToRenderer(GLRenderer* renderer, FboBind bindType = FboBind::READ_AND_DRAW);

  friend void ::Rendering::GL::State::GLBindState::bindFramebuffer(
      const ::Rendering::GL::Resources::GLFramebufferShPtr&,
      ::Rendering::GL::Resources::FboBind);
  friend class ::Rendering::GL::GLResourceManager;
};

}  // namespace Resources
}  // namespace GL
}  // namespace Rendering

#endif  // RENDERING_GL_RESOURCES_GLFRAMEBUFFER_H_
