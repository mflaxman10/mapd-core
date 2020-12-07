#include "Tests/RenderTests/Utils/ImageUtils.h"

#include <boost/filesystem.hpp>

#include <iostream>
#include <string>
#include <vector>

#include "GfxDriver/Resources/AttachmentManager.h"
#include "GfxDriver/Resources/Texture2d.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "Tests/RenderTests/ThirdParty/stb/stb_image_write.h"
#define STB_IMAGE_IMPLEMENTATION
#include "Tests/RenderTests/ThirdParty/stb/stb_image.h"

using namespace gfx;
namespace filesystem = boost::filesystem;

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

//
// GoldenImage class
//
namespace {
static std::string build_png_filename(const std::string& base,
                                      const std::string& file,
                                      const std::string& driver_suffix,
                                      const bool append_driver_suffix) {
  if (append_driver_suffix) {
    return base + file + driver_suffix + ".png";
  } else {
    return base + file + ".png";
  }
}
}  // namespace

GoldenImage::GoldenImage(std::string_view base_path,
                         gfx::DriverType driver_type,
                         bool force_write)
    : base_path_{base_path}
    , driver_suffix_{driver_type == DriverType::kOpenGL ? "_gl" : "_vk"}
    , force_write_{force_write} {
  if (force_write_) {
    std::cerr << "GoldenImage is in force_write mode and will overwrite golden images"
              << std::endl;
  }
}

testing::AssertionResult GoldenImage::write(Framebuffer& framebuffer,
                                            const Framebuffer::Attachment attachment,
                                            const std::string& base_filename,
                                            const bool append_driver_suffix) const {
  auto png_filename =
      build_png_filename(base_path_, base_filename, driver_suffix_, append_driver_suffix);
  write_png_image(framebuffer, attachment, png_filename);

  // Check if file written successfully
  if (!filesystem::exists(png_filename)) {
    return testing::AssertionFailure() << "Failed to write golden image file";
  }
  return testing::AssertionSuccess();
}

testing::AssertionResult GoldenImage::write(const std::vector<uint8_t>& pixels,
                                            const uint32_t width,
                                            const uint32_t height,
                                            const std::string& base_filename,
                                            const bool append_driver_suffix) const {
  auto png_filename =
      build_png_filename(base_path_, base_filename, driver_suffix_, append_driver_suffix);
  write_png_image(pixels, width, height, png_filename);

  // Check if file written successfully
  if (!filesystem::exists(png_filename)) {
    return testing::AssertionFailure() << "Failed to write golden image file";
  }
  return testing::AssertionSuccess();
}

testing::AssertionResult GoldenImage::compare(Framebuffer& framebuffer,
                                              const Framebuffer::Attachment attachment,
                                              const std::string& base_filename,
                                              const bool append_driver_suffix) const {
  // Get images
  auto [width, height, format, pixels] =
      get_pixels_from_framebuffer(framebuffer, attachment);

  return compare(pixels,
                 width,
                 height,
                 pixelFormatDataSize(format),
                 base_filename,
                 append_driver_suffix);
}

testing::AssertionResult GoldenImage::compare(const std::vector<uint8_t>& pixels,
                                              const uint32_t width,
                                              const uint32_t height,
                                              const uint32_t pixel_format_channels,
                                              const std::string& base_filename,
                                              const bool append_driver_suffix) const {
  if (force_write_) {
    return write(pixels, width, height, base_filename, append_driver_suffix);
  } else {
    auto png_filename = build_png_filename(
        base_path_, base_filename, driver_suffix_, append_driver_suffix);

    auto [golden_image_width,
          golden_image_height,
          golden_image_channels,
          golden_image_pixels] = read_png_image(png_filename);

    // Check if golden image exists
    if (!filesystem::exists(png_filename)) {
      return testing::AssertionFailure() << "Golden image file does not exist";
    }
    // Compare metadata and pixels
    if (width != static_cast<uint32_t>(golden_image_width)) {
      return testing::AssertionFailure()
             << "Render width does not match: golden_image=" << golden_image_width
             << " but render=" << width;
    }
    if (height != static_cast<uint32_t>(golden_image_height)) {
      return testing::AssertionFailure()
             << "Render height does not match: golden_image=" << golden_image_height
             << " but render=" << height;
    }
    if (pixel_format_channels != static_cast<uint32_t>(golden_image_channels)) {
      return testing::AssertionFailure()
             << "Image channel count does not match, (wrong PixelFormat?): golden_image="
             << golden_image_channels << " but render=" << pixel_format_channels;
    }
    if (pixels != golden_image_pixels) {
      return testing::AssertionFailure() << "Pixels do not match";
    }
    return testing::AssertionSuccess();
  }
}
