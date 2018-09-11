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
  void addAttachment(gl::GLenum attachment, gl::GLuint tex, gl::GLenum target);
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

  bool _didColorAttachmentsChange;
  std::vector<gl::GLenum> _activeColorAttachments;
  AttachmentMap _attachmentMap;
  int _maxColorAttachments;

  friend class ::Rendering::GL::Resources::GLFramebuffer;
};

}  // namespace detail

typedef std::map<gl::GLenum, GLTexture2dShPtr> GLFramebufferAttachmentMap;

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

  uint32_t getWidth() const;
  uint32_t getHeight() const;
  uint32_t getNumSamples() const;

  void readPixels(gl::GLenum attachment,
                  uint32_t startx,
                  uint32_t starty,
                  uint32_t width,
                  uint32_t height,
                  gl::GLenum format,
                  gl::GLenum type,
                  gl::GLvoid* data);

  void blitToFramebuffer(GLFramebuffer& dstFbo,
                         gl::GLenum srcAttachment,
                         uint32_t srcX,
                         uint32_t srcY,
                         uint32_t srcWidth,
                         uint32_t srcHeight,
                         gl::GLenum dstAttachment,
                         uint32_t dstX,
                         uint32_t dstY,
                         uint32_t dstWidth,
                         uint32_t dstHeight,
                         gl::GLenum filter);

  void copyPixelsToBoundPixelBuffer(gl::GLenum attachment,
                                    uint32_t startx,
                                    uint32_t starty,
                                    uint32_t width,
                                    uint32_t height,
                                    uint64_t offsetBytes,
                                    gl::GLenum format,
                                    gl::GLenum type);

  void copyPixelsToPixelBuffer(gl::GLenum attachment,
                               uint32_t startx,
                               uint32_t starty,
                               uint32_t width,
                               uint32_t height,
                               uint64_t offsetBytes,
                               gl::GLenum format,
                               gl::GLenum type,
                               GLPixelBuffer2dShPtr& pbo);

  void resize(uint32_t width, uint32_t height);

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

  // attachment manager
  detail::AttachmentContainer _attachmentManager;

  void _initResource(const GLFramebufferAttachmentMap& attachments);
  void _cleanupResource() final;
  void _makeEmpty() final;

  friend void ::Rendering::GL::State::GLBindState::bindFramebuffer(
      const ::Rendering::GL::Resources::GLFramebufferShPtr&,
      ::Rendering::GL::Resources::FboBind);
  friend class ::Rendering::GL::GLResourceManager;
};

}  // namespace Resources
}  // namespace GL
}  // namespace Rendering

#endif  // RENDERING_GL_RESOURCES_GLFRAMEBUFFER_H_
