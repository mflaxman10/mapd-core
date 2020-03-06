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
  CHECK(pass_width == width && pass_height == height);
  CHECK(raw_pass_data.try_emplace(pass_idx, width, height).second)
      << "Pass index " << pass_idx << " already exists.";
}

void RawRenderData::addColorRenderPass(const int pass_idx,
                                       const int32_t pass_width,
                                       const int32_t pass_height,
                                       const int num_pixel_channels,
                                       const int num_pixel_samples,
                                       const std::vector<std::byte>& pixels,
                                       const IdBufferTuple& id_buffers) {
  CHECK(pass_width == width && pass_height == height);
  CHECK(raw_pass_data
            .try_emplace(pass_idx,
                         width,
                         height,
                         num_pixel_channels,
                         num_pixel_samples,
                         pixels,
                         id_buffers)
            .second)
      << "Pass index " << pass_idx << " already exists.";
}

void RawRenderData::addCompressedColorRenderPass(const int pass_idx,
                                                 const int32_t pass_width,
                                                 const int32_t pass_height,
                                                 const int num_pixel_channels,
                                                 const int num_pixel_samples,
                                                 std::vector<std::byte>&& pixels,
                                                 std::vector<std::byte>&& rowids_a,
                                                 std::vector<std::byte>&& rowids_b,
                                                 std::vector<std::byte>&& table_ids) {
  CHECK(pass_width == width && pass_height == height);
  CHECK(raw_pass_data
            .try_emplace(pass_idx,
                         width,
                         height,
                         num_pixel_channels,
                         num_pixel_samples,
                         std::move(pixels),
                         std::move(rowids_a),
                         std::move(rowids_b),
                         std::move(table_ids))
            .second)
      << "Pass index " << pass_idx << " already exists.";
}

void RawRenderData::addAccumulationRenderPass(const int pass_idx,
                                              const int32_t pass_width,
                                              const int32_t pass_height,
                                              const int32_t data_width,
                                              const int32_t data_height,
                                              const int32_t data_depth,
                                              const AccumDataVector& accum_data,
                                              const IdBufferTuple& id_buffers) {
  CHECK(pass_width == width && pass_height == height);
  CHECK(raw_pass_data
            .try_emplace(pass_idx,
                         width,
                         height,
                         data_width,
                         data_height,
                         data_depth,
                         accum_data,
                         id_buffers)
            .second)
      << "Pass index " << pass_idx << " already exists.";
}

void RawRenderData::addCompressedAccumulationRenderPass(
    const int pass_idx,
    const int32_t pass_width,
    const int32_t pass_height,
    const int32_t pass_depth,
    std::vector<std::byte>&& accumData,
    std::vector<std::byte>&& rowids_a,
    std::vector<std::byte>&& rowids_b,
    std::vector<std::byte>&& table_ids) {
  CHECK(pass_width == width && pass_height == height);
  CHECK(raw_pass_data
            .try_emplace(pass_idx,
                         width,
                         height,
                         pass_depth,
                         std::move(accumData),
                         std::move(rowids_a),
                         std::move(rowids_b),
                         std::move(table_ids))
            .second)
      << "Pass index " << pass_idx << " already exists.";
}

size_t RawRenderData::getTotalCompressedBytes() const {
  size_t num_bytes = 0;
  for (auto& itr : raw_pass_data) {
    num_bytes += itr.second.getCompressedBytes();
  }
  return num_bytes;
}

}  // namespace QueryRenderer
