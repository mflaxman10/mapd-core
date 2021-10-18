#include "Tests/RenderTests/Utils/ImageUtils.h"

#include <boost/filesystem.hpp>

#include <iostream>
#include <string>
#include <vector>

#include "GfxDriver/Resources/AttachmentManager.h"
#include "GfxDriver/Resources/Texture.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "Tests/RenderTests/ThirdParty/stb/stb_image_write.h"
#define STB_IMAGE_IMPLEMENTATION
#include "Tests/RenderTests/ThirdParty/stb/stb_image.h"

using namespace gfx;
namespace filesystem = boost::filesystem;

//
// remap_pixel_buffer_to_rgba
//
// TODO: need hardware format for depth
void remap_byte_buffer_to_rgba(const PixelFormat pixel_format,
                               std::vector<uint8_t>& pixels,
                               DriverType driver_type) {
  // For d24_s8, Vulkan packs depth into low bits, GL into high bits
  auto unpack_d24_s8_vk = [](uint8_t* byte_ptr) -> float {
    uint32_t ival = *reinterpret_cast<uint32_t*>(byte_ptr);
    float depth = static_cast<float>(ival & 0x00FFFFFF);
    depth /= 16777216.f;  // 2^24 to normalize
    return depth;
  };

  auto unpack_d24_s8_gl = [](uint8_t* byte_ptr) -> float {
    uint32_t ival = *reinterpret_cast<uint32_t*>(byte_ptr);
    float depth = static_cast<float>(ival >> 8);
    depth /= 16777216.f;  // 2^24 to normalize
    return depth;
  };

  auto unpack_d32 = [](uint8_t* byte_ptr) -> float {
    return *reinterpret_cast<float*>(byte_ptr);
  };

  std::function<float(uint8_t*)> remap_func;
  const auto stride = 4;
  switch (pixel_format) {
    case PixelFormat::kDepth:
    case PixelFormat::kDepthStencil:
      remap_func =
          driver_type == DriverType::kOpenGL ? unpack_d24_s8_gl : unpack_d24_s8_vk;
      break;
    case PixelFormat::kDepthHighP:
    case PixelFormat::kDepthStencilHighP:
      remap_func = unpack_d32;
      break;
    default:
      CHECK(false) << "PixelFormat not supported by remap_byte_buffer_to_rgba";
  }

  // Get min / max values
  uint8_t* pixel_data = pixels.data();
  auto const pixel_data_size = pixels.size();
  float min = 1.0f;
  float max = 0.0f;
  uint8_t* ptr = pixel_data;
  uint8_t* read_end = pixel_data + pixel_data_size;
  for (; ptr < read_end; ptr += stride) {
    float val = fabs(remap_func(ptr));
    min = val > 0.0f ? std::min(val, min) : min;
    max = std::max(val, max);
  }

  // remap values 0..255
  float scale = max > 0.0f ? 1.0f / (max - min) : 0.0f;
  float offset = min;
  for (ptr = pixel_data; ptr < read_end; ptr += stride) {
    float val = remap_func(ptr);
    val = (val > 0.0f) ? (val - offset) * scale : 0.0f;
    uint8_t uval = static_cast<uint8_t>(val * 255.0f);
    ptr[0] = uval;
    ptr[1] = uval;
    ptr[2] = uval;
    ptr[3] = 255;
  }
#if 0
  std::cout << "min: " << min << " max: " << max << std::endl;
#endif
}

//
// get_pixels_from_framebuffer
//
GetPixelsResult get_pixels_from_framebuffer(Framebuffer& framebuffer,
                                            const Framebuffer::Attachment attachment) {
  auto texture = framebuffer.getAttachmentManager().getAttachmentTexture(attachment);
  CHECK(texture);
  return get_pixels_from_texture(*texture);
}

//
// get_pixels_from_texture
//
GetPixelsResult get_pixels_from_texture(const Texture& texture) {
  auto width = texture.getWidth();
  auto height = texture.getHeight();
  auto pixel_format = texture.getPixelFormat();
  auto data_size = pixelFormatDataSize(pixel_format);

  std::vector<uint8_t> pixels(width * height * data_size, 0);
  texture.getPixels(width, height, 1, pixel_format, pixels.data(), pixels.size());

  // remap format to 32-bit RGBA
  if (!is_color_pixel_format(pixel_format)) {
    remap_byte_buffer_to_rgba(
        pixel_format, pixels, texture.getDeviceContext().getDriverType());
  } else if (pixel_format == PixelFormat::kR32UI) {
    // Force what will become alpha to be opaque
    for (size_t i = 0; i < pixels.size(); i += 4) {
      pixels[i + 3] = 255;
    }
  }
  return {width, height, pixel_format, std::move(pixels)};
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

void write_png_image(const GetPixelsResult& pixel_result, const std::string& filename) {
  auto const& [width, height, pixel_format, pixels] = pixel_result;
  CHECK(is_color_pixel_format(pixel_format));
  stbi_write_png(filename.c_str(), width, height, 4, pixels.data(), width * 4);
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
    , driver_type_{driver_type}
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

testing::AssertionResult GoldenImage::autoCompareDrivers(
    Framebuffer& framebuffer,
    const Framebuffer::Attachment attachment,
    const std::string& base_filename,
    const uint32_t failed_pixel_count_tolerance,
    const uint8_t max_delta_per_channel_tolerance) const {
  if (driver_type_ == gfx::DriverType::kVulkan) {
    return write(framebuffer, Framebuffer::Attachment::kColor0, base_filename);
  } else {
    return compare(framebuffer,
                   Framebuffer::Attachment::kColor0,
                   base_filename,
                   false,
                   failed_pixel_count_tolerance,
                   max_delta_per_channel_tolerance);
  }
}

testing::AssertionResult GoldenImage::compare(
    Framebuffer& framebuffer,
    const Framebuffer::Attachment attachment,
    const std::string& base_filename,
    const bool append_driver_suffix,
    const uint32_t failed_pixel_count_tolerance,
    const uint8_t max_delta_per_channel_tolerance) const {
  // Get images
  auto [width, height, format, pixels] =
      get_pixels_from_framebuffer(framebuffer, attachment);

  return compare(pixels,
                 width,
                 height,
                 pixelFormatDataSize(format),
                 base_filename,
                 append_driver_suffix,
                 failed_pixel_count_tolerance,
                 max_delta_per_channel_tolerance);
}

testing::AssertionResult GoldenImage::compare(
    const std::vector<uint8_t>& pixels,
    const uint32_t width,
    const uint32_t height,
    const uint32_t pixel_format_channels,
    const std::string& base_filename,
    const bool append_driver_suffix,
    const uint32_t failed_pixel_count_tolerance,
    const uint8_t max_delta_per_channel_tolerance) const {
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
      uint32_t failed_pixel_count = 0;
      size_t num_pixels = pixels.size() / pixel_format_channels;
      auto* pixel = pixels.data();
      auto* golden = golden_image_pixels.data();
      uint8_t max_channel_delta = 0;
      for (size_t i = 0; i < num_pixels;
           ++i, pixel += pixel_format_channels, golden += pixel_format_channels) {
        uint32_t did_pixel_fail = 0u;
        for (uint32_t channel = 0; channel < pixel_format_channels; ++channel) {
          uint8_t channel_delta =
              static_cast<uint8_t>(abs(static_cast<int16_t>(pixel[channel]) -
                                       static_cast<int16_t>(golden[channel])));
          if (channel_delta) {
            max_channel_delta = std::max(channel_delta, max_channel_delta);
            did_pixel_fail = 1u;
          }
        }
        failed_pixel_count += did_pixel_fail;
      }
      if ((failed_pixel_count > failed_pixel_count_tolerance) ||
          (max_channel_delta > max_delta_per_channel_tolerance)) {
        return testing::AssertionFailure()
               << failed_pixel_count
               << " pixels do not match. Max delta = " << +max_channel_delta;
      }
    }
    return testing::AssertionSuccess();
  }
}

void GoldenImage::writeImage(const gfx::Texture& texture,
                             const std::string& base_filename,
                             const bool append_driver_suffix) const {
  auto pixels = get_pixels_from_texture(texture);
  auto png_filename =
      build_png_filename(base_path_, base_filename, driver_suffix_, append_driver_suffix);
  write_png_image(pixels, png_filename);
}

void GoldenImage::writeImageVector(
    const std::vector<gfx::resource_ptr<gfx::Texture>>& textures,
    const std::string& base_filename,
    const bool append_driver_suffix) const {
  for (size_t i = 0; i < textures.size(); ++i) {
    auto pixels = get_pixels_from_texture(*textures[i]);
    std::string png_filename;
    if (append_driver_suffix) {
      png_filename = base_path_ + base_filename + driver_suffix_;
    } else {
      png_filename = base_path_ + base_filename;
    }
    png_filename += "_" + std::to_string(i) + ".png";
    write_png_image(pixels, png_filename);
  }
}
