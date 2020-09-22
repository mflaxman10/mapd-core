#pragma once

#include "GfxDriver/Resources/ResourceManager.h"

using RenderTargetDesc = std::pair<gfx::PixelFormat, gfx::Framebuffer::Attachment>;
using RenderTargetReturn =
    std::pair<gfx::AttachmentManager, std::vector<gfx::resource_ptr<gfx::Texture2d>>>;

/**
 * Utility to build an attachment manager with associated textures.
 * The returned texture 2d resources need to be destroyed by the caller.
 */
RenderTargetReturn build_attachments(gfx::ResourceManager& resource_mgr,
                                     const uint32_t width,
                                     const uint32_t height,
                                     const std::vector<RenderTargetDesc>& target_descs);
