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
  return (_attachmentMap.find(attachment) != _attachmentMap.end());
}

void AttachmentManager::addAttachment(const Framebuffer::Attachment attachment,
                                      Texture2d* texturePtr) {
  // we must not already have an attachment of this type
  auto itr = _attachmentMap.find(attachment);
  CHECK(itr == _attachmentMap.end());
  // add it to the map
  AttachmentData data = {attachment, texturePtr, true};
  _attachmentMap.insert(data);
}

void AttachmentManager::removeAttachment(const Framebuffer::Attachment attachment) {
  _attachmentMap.erase(attachment);
}

void AttachmentManager::validateAttachments(uint32_t width,
                                            uint32_t height,
                                            uint32_t num_samples) {
  for (auto itr = _attachmentMap.begin(); itr != _attachmentMap.end(); ++itr) {
    auto* texture = itr->texturePtr;
    CHECK(texture);
    CHECK_EQ(texture->getWidth(), width);
    CHECK_EQ(texture->getHeight(), height);
    CHECK_EQ(texture->getNumSamples(), num_samples);
  }
}

void AttachmentManager::enableAllAttachments() {
  ChangeActive enabled(true);
  for (auto itr = _attachmentMap.begin(); itr != _attachmentMap.end(); ++itr) {
    _attachmentMap.modify(itr, enabled);
  }
}

void AttachmentManager::disableAllAttachments() {
  ChangeActive disabled(false);
  for (auto itr = _attachmentMap.begin(); itr != _attachmentMap.end(); ++itr) {
    _attachmentMap.modify(itr, disabled);
  }
}

void AttachmentManager::enableAttachments(
    const Framebuffer::AttachmentVector& attachments) {
  ChangeActive enabled(true);
  for (auto const& attachment : attachments) {
    auto itr = _attachmentMap.find(attachment);
    if (itr != _attachmentMap.end()) {
      _attachmentMap.modify(itr, enabled);
    }
  }
}

void AttachmentManager::disableAttachments(
    const Framebuffer::AttachmentVector& attachments) {
  ChangeActive disabled(false);
  AttachmentMap _attachmentMap;
  for (auto const& attachment : attachments) {
    auto itr = _attachmentMap.find(attachment);
    if (itr != _attachmentMap.end()) {
      _attachmentMap.modify(itr, disabled);
    }
  }
}

void AttachmentManager::enableAttachment(const Framebuffer::Attachment attachment) {
  ChangeActive enabled(true);
  auto itr = _attachmentMap.find(attachment);
  if (itr != _attachmentMap.end()) {
    _attachmentMap.modify(itr, enabled);
  }
}

void AttachmentManager::disableAttachment(const Framebuffer::Attachment attachment) {
  ChangeActive disabled(false);
  auto itr = _attachmentMap.find(attachment);
  if (itr != _attachmentMap.end()) {
    _attachmentMap.modify(itr, disabled);
  }
}

void AttachmentManager::setEnabledAttachments(
    const Framebuffer::AttachmentVector& attachments) {
  disableAllAttachments();
  enableAttachments(attachments);
}

void AttachmentManager::setDisabledAttachments(
    const Framebuffer::AttachmentVector& attachments) {
  enableAllAttachments();
  disableAttachments(attachments);
}

Framebuffer::AttachmentVector AttachmentManager::getAllAttachments() const {
  Framebuffer::AttachmentVector rtn;
  const AttachmentMap_in_order& inOrder = _attachmentMap.get<inorder>();
  std::for_each(inOrder.begin(), inOrder.end(), [&rtn](const AttachmentData& item) {
    rtn.push_back(item.attachment);
  });
  return rtn;
}

Framebuffer::AttachmentVector AttachmentManager::getEnabledAttachments() const {
  Framebuffer::AttachmentVector rtn;
  const AttachmentMap_in_order& inOrder = _attachmentMap.get<inorder>();
  std::for_each(inOrder.begin(), inOrder.end(), [&rtn](const AttachmentData& item) {
    if (item.active) {
      rtn.push_back(item.attachment);
    }
  });
  return rtn;
}

Framebuffer::AttachmentVector AttachmentManager::getDisabledAttachments() const {
  Framebuffer::AttachmentVector rtn;
  const AttachmentMap_in_order& inOrder = _attachmentMap.get<inorder>();
  std::for_each(inOrder.begin(), inOrder.end(), [&rtn](const AttachmentData& item) {
    if (!item.active) {
      rtn.push_back(item.attachment);
    }
  });
  return rtn;
}

Framebuffer::AttachmentVector AttachmentManager::getEnabledColorAttachments() const {
  Framebuffer::AttachmentVector rtn;
  const AttachmentMap_in_order& inOrder = _attachmentMap.get<inorder>();
  std::for_each(inOrder.begin(), inOrder.end(), [&rtn](const AttachmentData& item) {
    if (item.active && isColorAttachment(item.attachment)) {
      rtn.push_back(item.attachment);
    }
  });
  return rtn;
}

Texture2d* AttachmentManager::getAttachmentTexture(
    const Framebuffer::Attachment attachment) const {
  auto itr = _attachmentMap.find(attachment);
  CHECK(itr != _attachmentMap.end());
  return itr->texturePtr;
}

Framebuffer::Layout AttachmentManager::getLayout() const {
  Framebuffer::Layout rtn;
  const AttachmentMap_in_order& inOrder = _attachmentMap.get<inorder>();
  std::for_each(inOrder.begin(), inOrder.end(), [&rtn](const AttachmentData& item) {
    rtn.attachments.push_back({item.attachment,
                               item.texturePtr->getPixelFormat(),
                               item.texturePtr->getNumSamples()});
  });
  return rtn;
}

void AttachmentManager::clear() {
  _attachmentMap.clear();
}

}  // namespace gfx
