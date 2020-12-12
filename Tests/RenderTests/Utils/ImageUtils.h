#pragma once

#include <string>
#include <vector>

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
