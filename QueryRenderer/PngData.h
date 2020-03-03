#ifndef QUERYRENDERER_PNGDATA_H_
#define QUERYRENDERER_PNGDATA_H_

#include <memory>
#include <string>

namespace QueryRenderer {

class PngData {
 public:
  PngData();
  explicit PngData(int width, int height);
  explicit PngData(int width,
                   int height,
                   const std::shared_ptr<unsigned char>& pixelsPtr,
                   int compressionLevel = -1);

  void writeToFile(const std::string& filename);

  bool isValid() const;
  std::string toString() const;

  // Check if compressionLevel is a valid value, throw otherwise
  // Current valid range is [0...9] (0=no compression, 9=max compression)
  // -1 = use default compression
  // TODO: std::optional
  static void validateCompressionLevel(int compressionLevel);

 private:
  void create(int width,
              int height,
              const std::shared_ptr<unsigned char>& pixelsPtr,
              int compressionLevel);

  std::shared_ptr<char> png_data_ptr_;
  int png_size_;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_PNGDATA_H_
