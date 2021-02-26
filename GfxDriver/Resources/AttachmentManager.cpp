#include "GfxDriver/Resources/AttachmentManager.h"

#include "GfxDriver/Resources/Texture2d.h"

namespace gfx {

/* static */ bool AttachmentManager::isColorAttachment(
    const Framebuffer::Attachment attachment) {
  return attachment == Framebuffer::Attachment::kColor0 ||
         attachment == Framebuffer::Attachment::kColor1 ||
         attachment == Framebuffer::Attachment::kColor2 ||
         attachment == Framebuffer::Attachment::kColor3;
}

bool AttachmentManager::hasAttachment(const Framebuffer::Attachment attachment) const {
  return (attachment_map_.find(attachment) != attachment_map_.end());
}

void AttachmentManager::setAttachment(const Framebuffer::Attachment attachment,
                                      Texture2d* texture) {
  CHECK(texture) << "Must be passed a texture!";
  if (frozen_layout_.attachments.size()) {
    // find in the map
    auto itr = attachment_map_.find(attachment);
    CHECK(itr != attachment_map_.end()) << "Attachment not found!";
    // ensure new texture has the same format as the old
    CHECK(itr->second.texture->getPixelFormat() == texture->getPixelFormat())
        << "New Texture has different PixelFormat!";
    CHECK(itr->second.texture->getNumSamples() == texture->getNumSamples())
        << "New Texture has different NumSamples!";
    // update texture
    itr->second.texture = texture;
  } else {
    // insert in map (must not already be present)
    CHECK(attachment_map_.try_emplace(attachment, texture, true).second)
        << "Attachment already exists!";
  }
}

void AttachmentManager::validateAttachments(uint32_t width,
                                            uint32_t height,
                                            uint32_t num_samples) {
  for (auto const& elem : attachment_map_) {
    auto* texture = elem.second.texture;
    CHECK(texture);
    CHECK_EQ(texture->getWidth(), width);
    CHECK_EQ(texture->getHeight(), height);
    CHECK_EQ(texture->getNumSamples(), num_samples);
  }
}

void AttachmentManager::enableAttachments(
    const Framebuffer::AttachmentVector& attachments) {
  for (auto const& attachment : attachments) {
    auto itr = attachment_map_.find(attachment);
    CHECK(itr != attachment_map_.end());
    itr->second.active = true;
  }
}

void AttachmentManager::disableAttachments(
    const Framebuffer::AttachmentVector& attachments) {
  for (auto const& attachment : attachments) {
    auto itr = attachment_map_.find(attachment);
    CHECK(itr != attachment_map_.end());
    itr->second.active = false;
  }
}

void AttachmentManager::setEnabledAttachments(
    const Framebuffer::AttachmentVector& attachments) {
  for (auto& elem : attachment_map_) {
    elem.second.active = false;
  }
  enableAttachments(attachments);
}

Framebuffer::AttachmentVector AttachmentManager::getAllAttachments() const {
  Framebuffer::AttachmentVector rtn;
  for (auto const& elem : attachment_map_) {
    rtn.push_back(elem.first);
  }
  return rtn;
}

Framebuffer::AttachmentSet AttachmentManager::getAllAttachmentsSet() const {
  Framebuffer::AttachmentSet rtn;
  for (auto const& elem : attachment_map_) {
    rtn.insert(elem.first);
  }
  return rtn;
}

Framebuffer::AttachmentVector AttachmentManager::getEnabledAttachments() const {
  Framebuffer::AttachmentVector rtn;
  for (auto const& elem : attachment_map_) {
    if (elem.second.active) {
      rtn.push_back(elem.first);
    }
  }
  return rtn;
}

Framebuffer::AttachmentVector AttachmentManager::getEnabledColorAttachments() const {
  Framebuffer::AttachmentVector rtn;
  for (auto const& elem : attachment_map_) {
    if (isColorAttachment(elem.first) && elem.second.active) {
      rtn.push_back(elem.first);
    }
  }
  return rtn;
}

Texture2d* AttachmentManager::getAttachmentTexture(
    const Framebuffer::Attachment attachment) const {
  auto itr = attachment_map_.find(attachment);
  CHECK(itr != attachment_map_.end());
  return itr->second.texture;
}

const Framebuffer::Layout& AttachmentManager::getLayout() {
  if (frozen_layout_.attachments.size() == 0) {
    uint32_t index = 0;
    for (auto const& elem : attachment_map_) {
      frozen_layout_.attachments.push_back({elem.first,
                                            elem.second.texture->getPixelFormat(),
                                            elem.second.texture->getNumSamples()});
      frozen_layout_.indices.try_emplace(elem.first, index++);
    }
  }
  return frozen_layout_;
}

void AttachmentManager::clear() {
  attachment_map_.clear();
  frozen_layout_.attachments.clear();
}

bool AttachmentManager::is_empty() const {
  return attachment_map_.empty();
}

}  // namespace gfx
