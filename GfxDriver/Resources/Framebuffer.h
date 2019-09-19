#pragma once

#include <map>
#include <vector>

#include "GfxDriver/Enums.h"
#include "GfxDriver/Resources/Resource.h"
#include "GfxDriver/Types.h"

namespace GfxDriver {

class Framebuffer : public Resource {
 public:
  enum class Attachment : uint8_t {
    kDepth,
    kStencil,
    kDepthStencil,
    kColor0,
    kColor1,
    kColor2,
    kColor3,
    kCOUNT
  };

  using AttachmentVector = std::vector<Attachment>;

  explicit Framebuffer(const DeviceContext& device_ctx);
  ~Framebuffer() override;
  Framebuffer() = delete;

  virtual uint32_t getWidth() const = 0;
  virtual uint32_t getHeight() const = 0;
  virtual uint32_t getNumSamples() const = 0;

  virtual void resize(const uint32_t width, const uint32_t height) = 0;

  virtual AttachmentManager& getAttachmentManager() const = 0;

  virtual void activateEnabledAttachmentsForDrawing() = 0;

 protected:
  uint32_t width_;
  uint32_t height_;
  uint32_t num_samples_;

  virtual void initResource() = 0;
};

std::string to_string(const Framebuffer::Attachment value);

};  // namespace GfxDriver

std::ostream& operator<<(std::ostream& os,
                         const GfxDriver::Framebuffer::Attachment value);
