#pragma once

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Resources/Framebuffer.h"

//
// get_pixels_from_framebuffer
//
// returns width, height, PixelFormat, and vector of pixels
//
using GetPixelsResult = std::tuple<int, int, gfx::PixelFormat, std::vector<uint8_t>>;
GetPixelsResult get_pixels_from_framebuffer(
    gfx::Framebuffer& framebuffer,
    const gfx::Framebuffer::Attachment attachment);

//
// write_png_image
//
// write any attachment consisting of 1, 2, 3, or 4 8-bit channels to a PNG file
//
void write_png_image(gfx::Framebuffer& framebuffer,
                     const gfx::Framebuffer::Attachment attachment,
                     const std::string& filename);

void write_png_image(const std::vector<uint8_t>& pixels,
                     const uint32_t width,
                     const uint32_t height,
                     const std::string& filename);

//
// read_png_image
//
// returns width, height, num channels, and vector of uint8_t pixels
//
using ReadImageResult = std::tuple<int, int, int, std::vector<uint8_t>>;
ReadImageResult read_png_image(const std::string& filename);

//
// compare_to_png_image
//
// compares any attachment consisting of 1, 2, 3, or 4 8-bit channels to a PNG file
// uses gtest EXPECTS macros to compare width, height, num channels, and pixel values
//
void compare_to_png_image(gfx::Framebuffer& framebuffer,
                          const gfx::Framebuffer::Attachment attachment,
                          const std::string& png_filename);

void compare_to_png_image(const std::vector<uint8_t>& pixels,
                          const uint32_t width,
                          const uint32_t height,
                          const std::string& png_filename);
//
// GoldenImage class
//
class GoldenImage {
 public:
  explicit GoldenImage(std::string_view base_filename,
                       gfx::DriverType driver_type,
                       bool force_write = false);

  // Compare pixels to golden image
  // Tolerances should only be used as a last resort, for renders where driver or
  // architecture differences create mismatches
  // failed_pixels_count_tolerance: maximum number of pixels that do not match exactly
  // max_delta_per_channel_tolerance: maximum allowed difference in any channel of any
  //   pixel (0-255)
  testing::AssertionResult compare(gfx::Framebuffer& framebuffer,
                                   const gfx::Framebuffer::Attachment attachment,
                                   const std::string& base_filename,
                                   const uint32_t failed_pixel_count_tolerance = 0u,
                                   const uint8_t max_delta_per_channel_tolerance = 0u,
                                   const bool append_driver_suffix = false) const;

  testing::AssertionResult compare(const std::vector<uint8_t>& pixels,
                                   const uint32_t width,
                                   const uint32_t height,
                                   const uint32_t pixel_format_channels,
                                   const std::string& base_filename,
                                   const uint32_t failed_pixel_count_tolerance = 0u,
                                   const uint8_t max_delta_per_channel_tolerance = 0u,
                                   const bool append_driver_suffix = false) const;

  testing::AssertionResult write(gfx::Framebuffer& framebuffer,
                                 const gfx::Framebuffer::Attachment attachment,
                                 const std::string& base_filename,
                                 const bool append_driver_suffix = false) const;

  testing::AssertionResult write(const std::vector<uint8_t>& pixels,
                                 const uint32_t width,
                                 const uint32_t height,
                                 const std::string& base_filename,
                                 const bool append_driver_suffix = false) const;

 private:
  std::string base_path_;
  std::string driver_suffix_;
  bool force_write_;
};
