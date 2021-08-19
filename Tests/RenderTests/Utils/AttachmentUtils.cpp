#include "Tests/RenderTests/Utils/AttachmentUtils.h"

RenderTargetReturn build_attachments(gfx::ResourceManager& resource_mgr,
                                     const uint32_t width,
                                     const uint32_t height,
                                     const std::vector<RenderTargetDesc>& target_descs) {
  gfx::AttachmentManager attachment_mgr;
  std::vector<gfx::resource_ptr<gfx::Texture>> textures;
  for (auto const& [pixel_format, attachment] : target_descs) {
    gfx::ImageUsageBits usage_bits =
        gfx::AttachmentManager::isColorAttachment(attachment)
            ? gfx::ImageUsageBits::kColorAttachmentBit
            : gfx::ImageUsageBits::kDepthStencilAttachmentBit;
    usage_bits |= gfx::ImageUsageBits::kSampledBit;
    usage_bits |= gfx::ImageUsageBits::kTransferSrcBit;
    usage_bits |= gfx::ImageUsageBits::kTransferDestBit;
    textures.emplace_back(resource_mgr.createTexture(
        "Test",
        width,
        height,
        1,
        pixel_format,
        1,
        false,
        usage_bits,
        gfx::get_default_sampler_state_for_format(pixel_format)));
    CHECK(textures.back());
    attachment_mgr.setAttachment(attachment, textures.back().get());
  }
  attachment_mgr.freezeLayout();
  return {attachment_mgr, std::move(textures)};
}
