#ifndef QUERYRENDERER_PNGDATA_H_
#define QUERYRENDERER_PNGDATA_H_

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace QueryRenderer {

class PngData {
 public:
  PngData() = default;
  explicit PngData(int width, int height);
  explicit PngData(int width,
                   int height,
                   const std::vector<std::byte>& pixels,
                   int compression_level = -1);

  void writeToFile(const std::string& filename);

  bool isValid() const;
  std::string toString() const;

  // Check if compressionLevel is a valid value, throw otherwise
  // Current valid range is [0...9] (0=no compression, 9=max compression)
  // -1 = use default compression
  // TODO: std::optional
  static void validateCompressionLevel(int compression_level);

 private:
  void create(int width,
              int height,
              const std::vector<std::byte>& pixels,
              int compression_level);

  std::vector<std::byte> png_data_;
  int png_size_;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_PNGDATA_H_
