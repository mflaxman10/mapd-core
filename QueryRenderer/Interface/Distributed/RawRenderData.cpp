#include "QueryRenderer/Interface/Distributed/RawRenderData.h"

#include "Shared/Logger.h"

namespace QueryRenderer {

bool RawRenderData::isEmpty() const {
  if (raw_pass_data.size() == 0 || width == 0 || height == 0) {
    return true;
  }
  for (auto& pass_data_itr : raw_pass_data) {
    if (!pass_data_itr.second.isEmpty()) {
      return false;
    }
  }
  return true;
}

void RawRenderData::addEmptyRenderPass(const int pass_idx,
                                       const int32_t pass_width,
                                       const int32_t pass_height) {
  CHECK(raw_pass_data.find(pass_idx) == raw_pass_data.end())
      << "Pass index " << pass_idx << " already exists.";
  CHECK(pass_width == width && pass_height == height);
  raw_pass_data.emplace(std::piecewise_construct,
                        std::forward_as_tuple(pass_idx),
                        std::forward_as_tuple(width, height));
}

void RawRenderData::addColorRenderPass(const int pass_idx,
                                       const int32_t pass_width,
                                       const int32_t pass_height,
                                       const int num_pixel_channels,
                                       const int num_pixel_samples,
                                       const std::shared_ptr<unsigned char>& pixels,
                                       const IdBufferTuple& id_buffers) {
  CHECK(raw_pass_data.find(pass_idx) == raw_pass_data.end())
      << "Pass index " << pass_idx << " already exists.";
  CHECK(pass_width == width && pass_height == height);
  raw_pass_data.emplace(
      std::piecewise_construct,
      std::forward_as_tuple(pass_idx),
      std::forward_as_tuple(
          width, height, num_pixel_channels, num_pixel_samples, pixels, id_buffers));
}

void RawRenderData::addCompressedColorRenderPass(const int pass_idx,
                                                 const int32_t pass_width,
                                                 const int32_t pass_height,
                                                 const int num_pixel_channels,
                                                 const int num_pixel_samples,
                                                 std::vector<uint8_t>&& pixels,
                                                 std::vector<uint8_t>&& rowids_a,
                                                 std::vector<uint8_t>&& rowids_b,
                                                 std::vector<uint8_t>&& table_ids) {
  CHECK(raw_pass_data.find(pass_idx) == raw_pass_data.end())
      << "Pass index " << pass_idx << " already exists.";
  CHECK(pass_width == width && pass_height == height);

  auto rtn = raw_pass_data.emplace(std::piecewise_construct,
                                   std::forward_as_tuple(pass_idx),
                                   std::forward_as_tuple(width,
                                                         height,
                                                         num_pixel_channels,
                                                         num_pixel_samples,
                                                         std::move(pixels),
                                                         std::move(rowids_a),
                                                         std::move(rowids_b),
                                                         std::move(table_ids)));

  CHECK(rtn.second);
}

void RawRenderData::addAccumulationRenderPass(const int pass_idx,
                                              const int32_t pass_width,
                                              const int32_t pass_height,
                                              const int32_t data_width,
                                              const int32_t data_height,
                                              const int32_t data_depth,
                                              const std::vector<uint32_t>& accum_data,
                                              const IdBufferTuple& id_buffers) {
  CHECK(raw_pass_data.find(pass_idx) == raw_pass_data.end())
      << "Pass index " << pass_idx << " already exists.";
  CHECK(pass_width == width && pass_height == height);
  raw_pass_data.emplace(
      std::piecewise_construct,
      std::forward_as_tuple(pass_idx),
      std::forward_as_tuple(
          width, height, data_width, data_height, data_depth, accum_data, id_buffers));
}

void RawRenderData::addCompressedAccumulationRenderPass(
    const int pass_idx,
    const int32_t pass_width,
    const int32_t pass_height,
    const int32_t pass_depth,
    std::vector<uint8_t>&& accumData,
    std::vector<uint8_t>&& rowids_a,
    std::vector<uint8_t>&& rowids_b,
    std::vector<uint8_t>&& table_ids) {
  CHECK(raw_pass_data.find(pass_idx) == raw_pass_data.end())
      << "Pass index " << pass_idx << " already exists.";
  CHECK(pass_width == width && pass_height == height);

  auto rtn = raw_pass_data.emplace(std::piecewise_construct,
                                   std::forward_as_tuple(pass_idx),
                                   std::forward_as_tuple(width,
                                                         height,
                                                         pass_depth,
                                                         std::move(accumData),
                                                         std::move(rowids_a),
                                                         std::move(rowids_b),
                                                         std::move(table_ids)));

  CHECK(rtn.second);
}

size_t RawRenderData::getTotalCompressedBytes() const {
  size_t num_bytes = 0;
  for (auto& itr : raw_pass_data) {
    num_bytes += itr.second.getCompressedBytes();
  }
  return num_bytes;
}

}  // namespace QueryRenderer
