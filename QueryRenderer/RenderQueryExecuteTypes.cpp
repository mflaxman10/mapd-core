#include "RenderQueryExecuteTypes.h"
#include <QueryEngine/RelAlgExecutor.h>
#include <Shared/Compressor.h>
#include <ThriftHandler/ee/MapDRenderHandler.h>

#define LOG_COMPRESSOR_TIMES_AND_RATIO 0

#if LOG_COMPRESSOR_TIMES_AND_RATIO
#include <Shared/measure.h>
#include <glog/logging.h>
#endif

namespace QueryRenderer {

PhysicalTableInfo::PhysicalTableInfo(const TableDescriptor& td)
    : SelectedTableInfo(td.tableId, td.tableName)
    , num_rows(td.fragmenter ? td.fragmenter->getNumRows() : 0) {}

PhysicalTableInfo::PhysicalTableInfo(TableId table_id,
                                     const std::string& table_name,
                                     const int64_t num_rows)
    : SelectedTableInfo(table_id, table_name), num_rows(num_rows) {}

bool PhysicalTableInfo::hasColumn(const Catalog_Namespace::Catalog& cat,
                                  const std::string& col) const {
  return cat.getMetadataForColumn(table_id, col) != nullptr;
}

OptionalStr PhysicalTableInfo::getOwningColName(
    const Catalog_Namespace::Catalog& cat,
    const Analyzer::TargetEntry& result_target) const {
  OptionalStr rtn;
  auto expr = result_target.get_expr();
  CHECK(expr) << "No expr for result_target: " << result_target.toString();
  std::set<const Analyzer::ColumnVar*,
           bool (*)(const Analyzer::ColumnVar*, const Analyzer::ColumnVar*)>
      colvar_set(Analyzer::ColumnVar::colvar_comp);

  expr->collect_column_var(colvar_set, false);
  if (colvar_set.size() == 1) {
    auto colvar = (*colvar_set.begin());
    auto col_table_id = colvar->get_table_id();
    if (col_table_id == table_id) {
      auto cd = cat.getMetadataForColumn(col_table_id, colvar->get_column_id());
      CHECK(cd) << colvar->get_table_id() << ":" << colvar->get_column_id();
      rtn = cd->columnName;
    }
  }
  return rtn;
}

ViewTableInfo::ViewTableInfo(const TableDescriptor& td,
                             std::unordered_set<std::string>&& target_tables,
                             TargetEntries&& target_columns)
    : SelectedTableInfo(td.tableId, td.tableName)
    , target_table_names(std::move(target_tables))
    , target_entries(std::move(target_columns)) {}

bool ViewTableInfo::hasColumn(const Catalog_Namespace::Catalog& cat,
                              const std::string& col) const {
  // TODO(croot): use a better datastructure for the lookup? This vector size is likely
  // very small, so this will suffice.
  return std::find_if(
             target_entries.begin(), target_entries.end(), [&col](const auto& target) {
               return target->get_resname() == col;
             }) != target_entries.end();
}

OptionalStr ViewTableInfo::getOwningColName(
    const Catalog_Namespace::Catalog& cat,
    const Analyzer::TargetEntry& result_target) const {
  OptionalStr rtn;
  if (hasColumn(cat, result_target.get_resname())) {
    rtn = result_target.get_resname();
  }
  return rtn;
}

OptionalStr ViewTableInfo::getAliasedColumn(const TableId table_id,
                                            const ColumnId col_id) const {
  OptionalStr rtn;
  auto itr = std::find_if(target_entries.begin(),
                          target_entries.end(),
                          [table_id, col_id](const auto& target) {
                            const auto expr = target->get_expr();
                            CHECK(expr) << "No expr for target: " << target->toString();
                            auto col_expr =
                                dynamic_cast<const Analyzer::ColumnVar*>(expr);
                            return col_expr && col_expr->get_table_id() == table_id &&
                                   col_expr->get_column_id() == col_id;
                          });

  if (itr != target_entries.end()) {
    rtn = (*itr)->get_resname();
  }
  return rtn;
}

void SQLSelectedTableContainer::clear() {
  phys_tables.clear();
  views.clear();
}

RawPassData::RawPassData(const int width,
                         const int height,
                         const int numPixelChannels,
                         const int numPixelSamples,
                         const std::shared_ptr<unsigned char>& inPixels,
                         const std::shared_ptr<uint32_t>& inRowIdsA,
                         const std::shared_ptr<uint32_t>& inRowIdsB,
                         const std::shared_ptr<int32_t>& inTableIds)
    : numPixelChannels(numPixelChannels), numPixelSamples(numPixelSamples) {
  const auto numPixels = width * height * numPixelChannels * numPixelSamples;

  const auto pixelBytes = numPixels * sizeof(unsigned char);
  pixels.resize(pixelBytes);
  const auto compressor = BloscCompressor::getCompressor();
#if LOG_COMPRESSOR_TIMES_AND_RATIO
  float ratio;
  const auto time_to_compress = measure<>::execution([&]() {
#endif
    const auto updated_len = compressor->compressOrMemcpy(
        (uint8_t*)inPixels.get(), (uint8_t*)&pixels[0], pixelBytes, 0);
    pixels.resize(updated_len);
#if LOG_COMPRESSOR_TIMES_AND_RATIO
    ratio = (float)updated_len / (float)pixelBytes;
  });
  LOG(INFO) << "Compress Pixels: " << time_to_compress << "ms, Ratio " << ratio;
#endif
  _initIdData(width, height, inRowIdsA, inRowIdsB, inTableIds);
}

RawPassData::RawPassData(const int width,
                         const int height,
                         const int dataWidth,
                         const int dataHeight,
                         const int dataDepth,
                         const std::vector<uint32_t>& inAccumData,
                         const std::shared_ptr<uint32_t>& inRowIdsA,
                         const std::shared_ptr<uint32_t>& inRowIdsB,
                         const std::shared_ptr<int32_t>& inTableIds)
    : numPixelChannels(0), numPixelSamples(0) {
  const auto numIds = width * height * dataDepth;
  const auto fullBytes = numIds * sizeof(uint32_t);
  accumData.resize(fullBytes);
  auto rawInData = &inAccumData[0];

  if (width < dataWidth || height < dataHeight) {
    // have to compensate for extra pixels for each scanline
    // NOTE: This assumes the input inAccumData is unused after this function.
    // TODO(croot): std::move the inAccumData so the API is cleaner.
    for (int z = 0, srcidx = 0, dstidx = 0; z < dataDepth;
         ++z, srcidx = dataWidth * dataHeight * z) {
      for (int i = 0; i < height; ++i, srcidx += dataWidth, dstidx += width) {
        std::memmove((void*)&rawInData[dstidx],
                     (void*)&rawInData[srcidx],
                     width * sizeof(uint32_t));
      }
    }
  }

  const auto compressor = BloscCompressor::getCompressor();
  auto updated_len =
      compressor->compressOrMemcpy((uint8_t*)rawInData, &accumData[0], fullBytes, 0);

  accumData.resize(updated_len);

  _initIdData(width, height, inRowIdsA, inRowIdsB, inTableIds);
}

void RawPassData::_initIdData(const int width,
                              const int height,
                              const std::shared_ptr<uint32_t>& inRowIdsA,
                              const std::shared_ptr<uint32_t>& inRowIdsB,
                              const std::shared_ptr<int32_t>& inTableIds) {
  const auto numId = width * height;
  const auto idBytes = numId * sizeof(uint32_t);
  const auto compressor = BloscCompressor::getCompressor();
  if (inRowIdsA) {
    rowIdsA.resize(idBytes);
    const auto compressedRowIdA_len =
        compressor->compressOrMemcpy((uint8_t*)inRowIdsA.get(), &rowIdsA[0], idBytes, 0);
    rowIdsA.resize(compressedRowIdA_len);

    tableIds.resize(idBytes);
    const auto compressedTableId_len = compressor->compressOrMemcpy(
        (uint8_t*)inTableIds.get(), &tableIds[0], idBytes, 0);
    tableIds.resize(compressedTableId_len);

    if (inRowIdsB) {
      rowIdsB.resize(idBytes);
      const auto compressedRowIdsB_len = compressor->compressOrMemcpy(
          (uint8_t*)inRowIdsB.get(), &rowIdsB[0], idBytes, 0);
      rowIdsB.resize(compressedRowIdsB_len);
    } else {
      rowIdsB.clear();
    }
  } else {
    rowIdsA.clear();
    rowIdsB.clear();
    tableIds.clear();
  }
}

std::unique_ptr<unsigned char[]> RawPassData::getUncompressedPixels(
    const int width,
    const int height) const {
  std::unique_ptr<unsigned char[]> data;

  if (!pixels.empty()) {
    const auto numPixels = width * height * numPixelChannels * numPixelSamples;
    const auto pixelBytes = numPixels * sizeof(unsigned char);
    data.reset(new unsigned char[numPixels]);
    auto obj_ptr = data.get();
    const auto compressor = BloscCompressor::getCompressor();
#if LOG_COMPRESSOR_TIMES_AND_RATIO
    const auto time_to_decompress = measure<>::execution([&]() {
#endif
      compressor->decompressOrMemcpy(
          (uint8_t*)&pixels[0], pixels.size(), (uint8_t*)&obj_ptr[0], pixelBytes);
#if LOG_COMPRESSOR_TIMES_AND_RATIO
    });
    LOG(INFO) << "Decompress Pixels: " << time_to_decompress << "ms";
#endif
  }

  return data;
}

std::unique_ptr<uint32_t[]> RawPassData::getUncompressedRowIdsA(const int width,
                                                                const int height) const {
  std::unique_ptr<uint32_t[]> data;

  if (!rowIdsA.empty()) {
    const auto pxsz = width * height;
    const auto px_bytesz = pxsz * sizeof(uint32_t);
    data.reset(new uint32_t[pxsz]);
    auto obj_ptr = data.get();
    const auto compressor = BloscCompressor::getCompressor();
    compressor->decompressOrMemcpy(
        (uint8_t*)&rowIdsA[0], rowIdsA.size(), (uint8_t*)&obj_ptr[0], px_bytesz);
  }

  return data;
}

std::unique_ptr<uint32_t[]> RawPassData::getUncompressedRowIdsB(const int width,
                                                                const int height) const {
  std::unique_ptr<uint32_t[]> data;

  if (!rowIdsB.empty()) {
    const auto pxsz = width * height;
    const auto px_bytesz = pxsz * sizeof(uint32_t);
    data.reset(new uint32_t[pxsz]);
    auto obj_ptr = data.get();
    const auto compressor = BloscCompressor::getCompressor();
    compressor->decompressOrMemcpy(
        (uint8_t*)&rowIdsB[0], rowIdsB.size(), (uint8_t*)&obj_ptr[0], px_bytesz);
  }

  return data;
}

std::unique_ptr<int32_t[]> RawPassData::getUncompressedTableIds(const int width,
                                                                const int height) const {
  std::unique_ptr<int32_t[]> data;

  if (!tableIds.empty()) {
    const auto pxsz = width * height;
    const auto px_bytesz = pxsz * sizeof(int32_t);
    data.reset(new int32_t[pxsz]);
    auto obj_ptr = data.get();
    const auto compressor = BloscCompressor::getCompressor();
    compressor->decompressOrMemcpy(
        (uint8_t*)&tableIds[0], tableIds.size(), (uint8_t*)&obj_ptr[0], px_bytesz);
  }

  return data;
}

std::vector<uint32_t> RawPassData::getUncompressedAccumData(const int width,
                                                            const int height) const {
  std::vector<uint32_t> data;
  if (!accumData.empty()) {
    const auto compressor = BloscCompressor::getCompressor();
    // we don't know the depth of the accumulation data here, so we need to get the
    // decompressed size from the compressor
    size_t compressed_size, decompressed_size, block_size;
    compressor->getBloscBufferSizes(
        accumData.data(), &compressed_size, &decompressed_size, &block_size);
    if (compressed_size) {
      CHECK_EQ(compressed_size, accumData.size());
      CHECK_LT(compressed_size, decompressed_size);
      CHECK_EQ(decompressed_size % sizeof(uint32_t), 0);
      data.resize(decompressed_size / sizeof(uint32_t));
      compressor->decompress(
          accumData.data(), reinterpret_cast<uint8_t*>(data.data()), decompressed_size);
    } else {
      CHECK_EQ(accumData.size() % sizeof(uint32_t), 0);
      data.resize(accumData.size() / sizeof(uint32_t));
      std::memcpy(data.data(), accumData.data(), accumData.size());
    }
  }
  return data;
}

bool RawRenderData::isEmpty() const {
  if (passData.size() == 0 || width == 0 || height == 0) {
    return true;
  }
  for (auto& passDataItr : passData) {
    if (!passDataItr.second.isEmpty()) {
      return false;
    }
  }
  return true;
}

void RawRenderData::addEmptyRenderPass(const int passIdx,
                                       const int passWidth,
                                       const int passHeight) {
  CHECK(passData.find(passIdx) == passData.end())
      << "Pass index " << passIdx << " already exists.";
  CHECK(passWidth == width && passHeight == height);
  passData.emplace(std::piecewise_construct,
                   std::forward_as_tuple(passIdx),
                   std::forward_as_tuple(width, height));
}

void RawRenderData::addColorRenderPass(const int passIdx,
                                       const int passWidth,
                                       const int passHeight,
                                       const int numPixelChannels,
                                       const int numPixelSamples,
                                       const std::shared_ptr<unsigned char>& inPixels,
                                       const std::shared_ptr<uint32_t>& inRowIdsA,
                                       const std::shared_ptr<uint32_t>& inRowIdsB,
                                       const std::shared_ptr<int32_t>& inTableIds) {
  CHECK(passData.find(passIdx) == passData.end())
      << "Pass index " << passIdx << " already exists.";
  CHECK(passWidth == width && passHeight == height);
  passData.emplace(std::piecewise_construct,
                   std::forward_as_tuple(passIdx),
                   std::forward_as_tuple(width,
                                         height,
                                         numPixelChannels,
                                         numPixelSamples,
                                         inPixels,
                                         inRowIdsA,
                                         inRowIdsB,
                                         inTableIds));
}

void RawRenderData::addCompressedColorRenderPass(const int passIdx,
                                                 const int passWidth,
                                                 const int passHeight,
                                                 const int numPixelChannels,
                                                 const int numPixelSamples,
                                                 std::vector<uint8_t>&& pixels,
                                                 std::vector<uint8_t>&& rowIdsA,
                                                 std::vector<uint8_t>&& rowIdsB,
                                                 std::vector<uint8_t>&& tableIds) {
  CHECK(passData.find(passIdx) == passData.end())
      << "Pass index " << passIdx << " already exists.";
  CHECK(passWidth == width && passHeight == height);

  auto rtn = passData.emplace(std::piecewise_construct,
                              std::forward_as_tuple(passIdx),
                              std::forward_as_tuple(width,
                                                    height,
                                                    numPixelChannels,
                                                    numPixelSamples,
                                                    std::move(pixels),
                                                    std::move(rowIdsA),
                                                    std::move(rowIdsB),
                                                    std::move(tableIds)));

  CHECK(rtn.second);
}

void RawRenderData::addAccumulationRenderPass(
    const int passIdx,
    const int passWidth,
    const int passHeight,
    const int dataWidth,
    const int dataHeight,
    const int dataDepth,
    const std::vector<uint32_t>& inAccumData,
    const std::shared_ptr<uint32_t>& inRowIdsA,
    const std::shared_ptr<uint32_t>& inRowIdsB,
    const std::shared_ptr<int32_t>& inTableIds) {
  CHECK(passData.find(passIdx) == passData.end())
      << "Pass index " << passIdx << " already exists.";
  CHECK(passWidth == width && passHeight == height);
  passData.emplace(std::piecewise_construct,
                   std::forward_as_tuple(passIdx),
                   std::forward_as_tuple(width,
                                         height,
                                         dataWidth,
                                         dataHeight,
                                         dataDepth,
                                         inAccumData,
                                         inRowIdsA,
                                         inRowIdsB,
                                         inTableIds));
}

void RawRenderData::addCompressedAccumulationRenderPass(const int passIdx,
                                                        const int passWidth,
                                                        const int passHeight,
                                                        std::vector<uint8_t>&& accumData,
                                                        std::vector<uint8_t>&& rowIdsA,
                                                        std::vector<uint8_t>&& rowIdsB,
                                                        std::vector<uint8_t>&& tableIds) {
  CHECK(passData.find(passIdx) == passData.end())
      << "Pass index " << passIdx << " already exists.";
  CHECK(passWidth == width && passHeight == height);

  auto rtn = passData.emplace(std::piecewise_construct,
                              std::forward_as_tuple(passIdx),
                              std::forward_as_tuple(width,
                                                    height,
                                                    std::move(accumData),
                                                    std::move(rowIdsA),
                                                    std::move(rowIdsB),
                                                    std::move(tableIds)));

  CHECK(rtn.second);
}

}  // namespace QueryRenderer
