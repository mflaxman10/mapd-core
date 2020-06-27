#pragma once

#include <memory>
#include <unordered_map>

#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/member.hpp>
#include <boost/multi_index/random_access_index.hpp>
#include <boost/multi_index_container.hpp>

#include "GfxDriver/Resources/Framebuffer.h"

namespace gfx {

/**
 * AttachmentManager
 *  Class used to manage attachments of a framebuffer
 */
class AttachmentManager {
 public:
  // @TODO(se) enforce minimum MAX_COLOR_ATTACHMENTS in DriverInstance
  AttachmentManager() = default;
  ~AttachmentManager() = default;

  bool hasAttachment(const Framebuffer::Attachment attachment) const;
  void addAttachment(const Framebuffer::Attachment attachment, Texture2d* texturePtr);
  void removeAttachment(const Framebuffer::Attachment attachment);

  static bool isColorAttachment(const Framebuffer::Attachment attachment);

  void validateAttachments(uint32_t width, uint32_t height, uint32_t num_samples);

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

  Texture2d* getAttachmentTexture(const Framebuffer::Attachment attachment) const;

  Framebuffer::Layout getLayout() const;

  void clear();

 private:
  struct AttachmentData {
    Framebuffer::Attachment attachment;
    Texture2d* texturePtr;
    bool active;
  };

  struct inorder {};

  struct ChangeActive {
    ChangeActive(bool active) : active(active) {}
    void operator()(AttachmentData& data) { data.active = active; }

   private:
    bool active;
  };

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

}  // namespace gfx
