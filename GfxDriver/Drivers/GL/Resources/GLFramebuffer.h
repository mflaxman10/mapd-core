#ifndef GFXDRIVER_GL_RESOURCES_GLFRAMEBUFFER_H_
#define GFXDRIVER_GL_RESOURCES_GLFRAMEBUFFER_H_

#include "../Types.h"
#include "GLResource.h"
#include "Types.h"

#include <GfxDriver/Resources/Framebuffer.h>
#include <GfxDriver/Types.h>

#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/member.hpp>
#include <boost/multi_index/random_access_index.hpp>
#include <boost/multi_index_container.hpp>

#include <memory>
#include <unordered_map>

namespace GfxDriver {
namespace GL {

namespace detail {

/**
 * AttachmentManager
 *  Class used to manage attachments of a framebuffer
 */

struct AttachmentData {
  Framebuffer::Attachment attachment;
  bool active;
};

struct inorder {};

struct ChangeActive {
  ChangeActive(bool active) : active(active) {}

  void operator()(AttachmentData& data) { data.active = active; }

 private:
  bool active;
};

class AttachmentManager {
 public:
  // @TODO(se) enforce minimum MAX_COLOR_ATTACHMENTS in DriverInstance
  AttachmentManager() = default;
  ~AttachmentManager() = default;

  bool hasAttachment(const Framebuffer::Attachment attachment) const;
  void addAttachment(const Framebuffer::Attachment attachment);
  void removeAttachment(const Framebuffer::Attachment attachment);

  void enableAllAttachments();
  void disableAllAttachments();
  void enableAttachments(const Framebuffer::AttachmentVector& attachments);
  void disableAttachments(const Framebuffer::AttachmentVector& attachments);
  void enableAttachment(const Framebuffer::Attachment attachment);
  void disableAttachment(const Framebuffer::Attachment attachment);
  void setEnabledAttachments(const Framebuffer::AttachmentVector& attachments);
  void setDisabledAttachments(const Framebuffer::AttachmentVector& attachments);

  Framebuffer::AttachmentVector getAllAttachments() const;
  Framebuffer::AttachmentVector getEnabledAttachments() const;
  Framebuffer::AttachmentVector getDisabledAttachments() const;
  Framebuffer::AttachmentVector getEnabledColorAttachments() const;

  void clear();

 private:
  using AttachmentMap = ::boost::multi_index_container<
      AttachmentData,
      ::boost::multi_index::indexed_by<
          // hashed on name
          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::member<AttachmentData,
                                           Framebuffer::Attachment,
                                           &AttachmentData::attachment>>,
          ::boost::multi_index::random_access<::boost::multi_index::tag<inorder>>>>;

  using AttachmentMap_in_order = AttachmentMap::index<inorder>::type;

  AttachmentMap _attachmentMap;
};

}  // namespace detail

///////////////////////////////////////////////////////////////////////
/**
 * GLFramebuffer
 *  Class used for managing framebuffers for backend rendering of
 *  database queries.
 */
class GLFramebuffer : public Framebuffer {
 public:
  explicit GLFramebuffer(const DeviceContext& deviceCtx,
                         AttachmentTextureMap attachmentTextureMap);
  ~GLFramebuffer() override;
  GLFramebuffer() = delete;

  ResourceHandle getResourceHandle() const final { return _fbo; }

  uint32_t getWidth() const final;
  uint32_t getHeight() const final;
  uint32_t getNumSamples() const final;

  // removed from abstract API
  void readPixels(const Attachment attachment,
                  const uint32_t startx,
                  const uint32_t starty,
                  const uint32_t width,
                  const uint32_t height,
                  const PixelFormat pixelFormat,
                  void* data);

  // removed from abstract API
  void blitToFramebuffer(Framebuffer& dstFbo,
                         const Attachment srcAttachment,
                         const uint32_t srcX,
                         const uint32_t srcY,
                         const uint32_t srcWidth,
                         const uint32_t srcHeight,
                         const Attachment dstAttachment,
                         const uint32_t dstX,
                         const uint32_t dstY,
                         const uint32_t dstWidth,
                         const uint32_t dstHeight,
                         const SamplerFilterMode filter);

  // removed from abstract API
  void copyPixelsToBoundPixelBuffer(const Attachment attachment,
                                    const uint32_t startx,
                                    const uint32_t starty,
                                    const uint32_t width,
                                    const uint32_t height,
                                    const uint64_t offsetBytes,
                                    const PixelFormat pixelFormat);

  void resize(const uint32_t width, const uint32_t height) final;

  bool hasAttachment(const Attachment attachment) final;
  void enableAllAttachments() final;
  void disableAllAttachments() final;
  void enableAttachments(const AttachmentVector& activeAttachments) final;
  void disableAttachments(const AttachmentVector& attachmentsToDisable) final;
  void enableAttachment(const Attachment attachment) final;
  void disableAttachment(const Attachment attachment) final;
  void setEnabledAttachments(const AttachmentVector& attachments) final;
  void setDisabledAttachments(const AttachmentVector& attachments) final;

  AttachmentVector getAllAttachments() const final;
  AttachmentVector getEnabledAttachments() const final;
  AttachmentVector getDisabledAttachments() const final;

  Texture2d* getAttachmentTexture(const Attachment attachment) const final;

  void activateEnabledAttachmentsForDrawing() final;

 private:
  // framebuffer object id
  gl::GLuint _fbo;

  // attachment textures
  // this should probably move into AttachmentManager
  AttachmentTextureMap _attachmentTextureMap;

  // attachment manager
  detail::AttachmentManager _attachmentManager;

  void _initResource() final;
  void _cleanupResource() final;
  void _makeEmpty() final;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_GLFRAMEBUFFER_H_
