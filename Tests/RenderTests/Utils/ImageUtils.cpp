#include "Tests/RenderTests/Utils/ImageUtils.h"

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "GfxDriver/Resources/AttachmentManager.h"
#include "GfxDriver/Resources/Texture2d.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "Tests/RenderTests/ThirdParty/stb/stb_image_write.h"
#define STB_IMAGE_IMPLEMENTATION
#include "Tests/RenderTests/ThirdParty/stb/stb_image.h"

using namespace gfx;

//
// get_pixels_from_framebuffer
//
GetPixelsResult get_pixels_from_framebuffer(Framebuffer& framebuffer,
                                            const Framebuffer::Attachment attachment) {
  auto width = framebuffer.getWidth();
  auto height = framebuffer.getHeight();
  auto texture = framebuffer.getAttachmentManager().getAttachmentTexture(attachment);
  CHECK(texture);
  auto pixel_format = texture->getPixelFormat();
  auto data_size = pixelFormatDataSize(pixel_format);
  std::vector<uint8_t> pixels(width * height * data_size, 0);
  framebuffer.readPixels(attachment, 0, 0, width, height, pixel_format, pixels.data());
  return {width, height, pixel_format, pixels};
}

//
// write_png_image
//
void write_png_image(Framebuffer& framebuffer,
                     const Framebuffer::Attachment attachment,
                     const std::string& filename) {
  auto [width, height, pixel_format, pixels] =
      get_pixels_from_framebuffer(framebuffer, attachment);
  write_png_image(pixels, width, height, filename);
}
void write_png_image(const std::vector<uint8_t>& pixels,
                     const uint32_t width,
                     const uint32_t height,
                     const std::string& filename) {
  auto result =
      stbi_write_png(filename.c_str(), width, height, 4, pixels.data(), width * 4);
  CHECK_NE(result, 0);
}

//
// read_png_image
//
ReadImageResult read_png_image(const std::string& filename) {
  int width;
  int height;
  int num_channels;
  auto* raw_data = stbi_load(filename.c_str(), &width, &height, &num_channels, 0);
  CHECK(raw_data);
  std::vector<uint8_t> data(raw_data, raw_data + (width * height * num_channels));
  stbi_image_free(raw_data);
  return {width, height, num_channels, data};
}

//
// compare_to_png_image
//
void compare_to_png_image(Framebuffer& framebuffer,
                          const Framebuffer::Attachment attachment,
                          const std::string& png_filename) {
  auto [render_width, render_height, render_format, rendered_pixels] =
      get_pixels_from_framebuffer(framebuffer, attachment);
  auto [golden_image_width,
        golden_image_height,
        golden_image_channels,
        golden_image_pixels] = read_png_image(png_filename);
  EXPECT_EQ(render_width, golden_image_width);
  EXPECT_EQ(render_height, golden_image_height);
  EXPECT_EQ(pixelFormatDataSize(render_format),
            static_cast<uint32_t>(golden_image_channels));
  EXPECT_TRUE(rendered_pixels == golden_image_pixels);
}
void compare_to_png_image(const std::vector<uint8_t>& pixels,
                          const uint32_t width,
                          const uint32_t height,
                          const std::string& png_filename) {
  auto [golden_image_width,
        golden_image_height,
        golden_image_channels,
        golden_image_pixels] = read_png_image(png_filename);
  EXPECT_EQ(width, static_cast<uint32_t>(golden_image_width));
  EXPECT_EQ(height, static_cast<uint32_t>(golden_image_height));
  EXPECT_TRUE(pixels == golden_image_pixels);
}
