/*
 * Copyright 2022 HEAVY.AI, Inc.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "QueryEngine/ErrorHandling.h"
#include "QueryEngine/Execute.h"
#include "QueryEngine/GroupByAndAggregate.h"
#include "QueryEngine/ResultSet.h"
#include "QueryEngine/ThriftSerializers.h"
#include "Shared/Compressor.h"
#include "Shared/likely.h"
#include "Shared/scope.h"
#include "gen-cpp/serialized_result_set_types.h"

#include <boost/smart_ptr/make_shared.hpp>

#include <future>

namespace {

bool has_varlen_agg_targets(const std::vector<TargetInfo>& targets) {
  bool ret = false;
  for (const auto& target : targets) {
    if (target.is_agg && (target.sql_type.is_varlen() ||
                          (target.sql_type.is_string() &&
                           target.sql_type.get_compression() == kENCODING_NONE))) {
      ret = true;
    }
  }
  return ret;
}
static constexpr size_t MAX_BUFFER = 2 * 1000 * 1000 * 1000;

void package_buffers(const std::string& block, TSerializedRows& serialized_rows) {
  auto compressor = BloscCompressor::getCompressor();
  serialized_rows.buffers_total_size = block.size();

  size_t num_of_buffers =
      (serialized_rows.buffers_total_size + MAX_BUFFER - 1) / MAX_BUFFER;
  for (size_t offset = 0; offset < num_of_buffers; offset++) {
    size_t len = (offset < (num_of_buffers - 1))
                     ? MAX_BUFFER
                     : serialized_rows.buffers_total_size % MAX_BUFFER;
    const auto time_to_compress = measure<>::execution([&]() {
      serialized_rows.buffers.emplace_back(
          compressor->compress(block.substr(offset * MAX_BUFFER, len)));
    });
    serialized_rows.total_compression_time_ms += time_to_compress;
    serialized_rows.buffer_lengths.emplace_back(len);
  }
}

void unpackage_buffers(int8_t* storage_buff, const TSerializedRows& serialized_rows) {
  auto compressor = BloscCompressor::getCompressor();
  size_t offset = 0;
  int current = 0;
  for (const auto& buff : serialized_rows.buffers) {
    // check for compression
    const auto uncompressed_result =
        compressor->decompress(buff, serialized_rows.buffer_lengths[current]);
    memcpy(storage_buff + offset, uncompressed_result.data(), uncompressed_result.size());
    offset += uncompressed_result.size();
    current++;
  }
}

}  // namespace

void ResultSet::serialize(TSerializedRows& serialized_rows) const {
  // Table Functions not (yet) allowed for distributed
  CHECK(!(query_mem_desc_.getQueryDescriptionType() ==
          QueryDescriptionType::TableFunction));
  if (!just_explain_ &&
      (query_mem_desc_.getQueryDescriptionType() == QueryDescriptionType::Projection ||
       !permutation_.empty())) {
    serializeProjection(serialized_rows);
    return;
  }
  if (!just_explain_) {
    if (storage_) {
      const auto storage_buffer =
          reinterpret_cast<const char*>(storage_->getUnderlyingBuffer());
      std::string temp_buffer = std::string(
          storage_buffer, storage_->query_mem_desc_.getBufferSizeBytes(device_type_));
      if (has_varlen_agg_targets(targets_)) {
        std::vector<std::string> varlen_buffer;
        serializeVarlenAggColumn(
            reinterpret_cast<int8_t*>(const_cast<char*>(temp_buffer.data())),
            varlen_buffer);
        serialized_rows.varlen_buffer.swap(varlen_buffer);
      }
      package_buffers(temp_buffer, serialized_rows);
      serialized_rows.target_init_vals = storage_->target_init_vals_;
      serializeCountDistinctColumns(serialized_rows);
    }
    serialized_rows.descriptor = QueryMemoryDescriptor::toThrift(query_mem_desc_);
    serialized_rows.targets = ThriftSerializers::target_infos_to_thrift(targets_);
  } else {
    serialized_rows.explanation = explanation_;
  }
  return;
}

namespace {

template <typename T>
struct VarlenScalarTargetValueSize {
  static auto get_transfer_size(int) { return sizeof(T); }
};

template <>
struct VarlenScalarTargetValueSize<int64_t> {
  static auto get_transfer_size(int runtime_size_hint) {
    auto size = static_cast<unsigned int>(runtime_size_hint);
    if (UNLIKELY(size != 8 && size != 4 && size != 2 && size != 1)) {
      LOG(FATAL) << "Cannot serialize type. Unrecognized type size: " << size;
    }
    return size;
  }
};

struct VarlenScalarTargetValueVisitor : public boost::static_visitor<void> {
  VarlenScalarTargetValueVisitor(const int element_size) : element_size(element_size) {}

  template <typename T>
  void operator()(const T value) {
    static_assert(
        std::is_fundamental<T>::value,
        "Unsupported operator type for varlen serializer scalar target visitor");

    auto transfer_size = VarlenScalarTargetValueSize<T>::get_transfer_size(element_size);
    auto* value_ptr = reinterpret_cast<const char*>(&value);
    std::copy(value_ptr, value_ptr + transfer_size, std::back_inserter(array_buf));
  }

  void operator()(const NullableString& s) {
    const auto str_ptr = boost::get<std::string>(&s);
    if (str_ptr) {
      array_buf.insert(array_buf.end(), *str_ptr->c_str(), str_ptr->length());
    }
  }

  std::vector<char> array_buf;
  int element_size;
};

struct GeoTargetValueVistor : public boost::static_visitor<void> {
  void operator()(const GeoPointTargetValuePtr& point_tv) {
    if (point_tv.coords_data) {
      auto coords_ptr = reinterpret_cast<const char*>(point_tv.coords_data->pointer);
      varlen_buf.emplace_back(coords_ptr, coords_ptr + point_tv.coords_data->length);
    }
  }
  void operator()(const GeoMultiPointTargetValuePtr& multipoint_tv) {
    if (multipoint_tv.coords_data) {
      auto coords_ptr = reinterpret_cast<const char*>(multipoint_tv.coords_data->pointer);
      varlen_buf.emplace_back(coords_ptr, coords_ptr + multipoint_tv.coords_data->length);
    }
  }
  void operator()(const GeoLineStringTargetValuePtr& linestring_tv) {
    if (linestring_tv.coords_data) {
      auto coords_ptr = reinterpret_cast<const char*>(linestring_tv.coords_data->pointer);
      varlen_buf.emplace_back(coords_ptr, coords_ptr + linestring_tv.coords_data->length);
    }
  }
  void operator()(const GeoMultiLineStringTargetValuePtr& multilinestring_tv) {
    if (multilinestring_tv.coords_data && multilinestring_tv.linestring_sizes_data) {
      auto coords_ptr =
          reinterpret_cast<const char*>(multilinestring_tv.coords_data->pointer);
      varlen_buf.emplace_back(coords_ptr,
                              coords_ptr + multilinestring_tv.coords_data->length);

      auto linestring_sizes_ptr = reinterpret_cast<const char*>(
          multilinestring_tv.linestring_sizes_data->pointer);
      auto linestring_sizes_length = multilinestring_tv.linestring_sizes_data->length;
      varlen_buf.emplace_back(linestring_sizes_ptr,
                              linestring_sizes_ptr + linestring_sizes_length);
    }
  }
  void operator()(const GeoPolyTargetValuePtr& poly_tv) {
    if (poly_tv.coords_data && poly_tv.ring_sizes_data) {
      auto coords_ptr = reinterpret_cast<const char*>(poly_tv.coords_data->pointer);
      varlen_buf.emplace_back(coords_ptr, coords_ptr + poly_tv.coords_data->length);

      auto ring_sz_ptr = reinterpret_cast<const char*>(poly_tv.ring_sizes_data->pointer);
      varlen_buf.emplace_back(ring_sz_ptr, ring_sz_ptr + poly_tv.ring_sizes_data->length);
    }
  }
  void operator()(const GeoMultiPolyTargetValuePtr& mpoly_tv) {
    if (mpoly_tv.coords_data && mpoly_tv.ring_sizes_data && mpoly_tv.ring_sizes_data) {
      auto coords_ptr = reinterpret_cast<const char*>(mpoly_tv.coords_data->pointer);
      varlen_buf.emplace_back(coords_ptr, coords_ptr + mpoly_tv.coords_data->length);

      auto ring_sz_ptr = reinterpret_cast<const char*>(mpoly_tv.ring_sizes_data->pointer);
      varlen_buf.emplace_back(ring_sz_ptr,
                              ring_sz_ptr + mpoly_tv.ring_sizes_data->length);

      auto poly_rings_ptr =
          reinterpret_cast<const char*>(mpoly_tv.poly_rings_data->pointer);
      varlen_buf.emplace_back(poly_rings_ptr,
                              poly_rings_ptr + mpoly_tv.poly_rings_data->length);
    }
  }

  std::vector<std::string> varlen_buf;
};

void serialize_projected_column(int8_t* col_ptr,
                                std::vector<std::string>& varlen_buffer,
                                const TargetValue& tv,
                                const SQLTypeInfo& ti) {
  if (ti.is_string() && ti.get_compression() == kENCODING_NONE) {
    const auto scalar_tv = boost::get<ScalarTargetValue>(&tv);
    CHECK(scalar_tv);
    const auto nullable_str = boost::get<NullableString>(scalar_tv);
    const auto str_p = boost::get<std::string>(nullable_str);
    if (str_p) {
      *reinterpret_cast<int32_t*>(col_ptr) = varlen_buffer.size();
      varlen_buffer.push_back(*str_p);
    } else {
      *reinterpret_cast<int32_t*>(col_ptr) = -1;
    }
    return;
  }
  if (ti.is_array()) {
    const auto arr_tv = boost::get<ArrayTargetValue>(&tv);
    CHECK(arr_tv);
    if (arr_tv->is_initialized()) {
      const auto& vec = arr_tv->get();
      *reinterpret_cast<int32_t*>(col_ptr) = varlen_buffer.size();
      if (ti.is_string_array()) {
        CHECK(ti.get_compression() == kENCODING_DICT);
      }

      const auto elem_ti = ti.get_elem_type();
      const auto elem_sz = ti.is_string_array() ? 4 : elem_ti.get_size();
      VarlenScalarTargetValueVisitor varlen_visitor(elem_sz);
      for (const auto& e : vec) {
        boost::apply_visitor(varlen_visitor, e);
      }
      varlen_buffer.emplace_back(varlen_visitor.array_buf.begin(),
                                 varlen_visitor.array_buf.end());
    } else {
      *reinterpret_cast<int32_t*>(col_ptr) = -1;
    }
    return;
  }
  if (ti.is_geometry()) {
    const auto geo_target_value = boost::get<GeoTargetValuePtr>(&tv);
    CHECK(geo_target_value);
    *reinterpret_cast<int32_t*>(col_ptr) = varlen_buffer.size();
    GeoTargetValueVistor geo_visitor;
    boost::apply_visitor(geo_visitor, *geo_target_value);
    varlen_buffer.insert(varlen_buffer.end(),
                         geo_visitor.varlen_buf.begin(),
                         geo_visitor.varlen_buf.end());
    return;
  }
  int64_t int_val{0};
  if (ti.is_integer() || ti.is_decimal() || ti.is_boolean() || ti.is_time() ||
      ti.is_timeinterval() || ti.is_string()) {
    const auto scalar_tv = boost::get<ScalarTargetValue>(&tv);
    CHECK(scalar_tv);
    const auto i64_p = boost::get<int64_t>(scalar_tv);
    CHECK(i64_p);
    int_val = *i64_p;
  }
  double double_val{0};
  float float_val{0};
  if (ti.is_fp()) {
    const auto scalar_tv = boost::get<ScalarTargetValue>(&tv);
    CHECK(scalar_tv);
    if (ti.get_type() == kDOUBLE) {
      const auto double_p = boost::get<double>(scalar_tv);
      CHECK(double_p);
      double_val = *double_p;
    } else {
      CHECK_EQ(kFLOAT, ti.get_type());
      const auto float_p = boost::get<float>(scalar_tv);
      CHECK(float_p);
      float_val = *float_p;
    }
  }
  switch (ti.get_type()) {
    case kBOOLEAN:
    case kTINYINT: {
      *reinterpret_cast<int8_t*>(col_ptr) = int_val;
      break;
    }
    case kSMALLINT: {
      *reinterpret_cast<int16_t*>(col_ptr) = int_val;
      break;
    }
    case kINT:
    case kCHAR:
    case kVARCHAR:
    case kTEXT: {
      *reinterpret_cast<int32_t*>(col_ptr) = int_val;
      break;
    }
    case kBIGINT:
    case kNUMERIC:
    case kDECIMAL:
    case kDATE:
    case kTIMESTAMP:
    case kTIME:
    case kINTERVAL_DAY_TIME:
    case kINTERVAL_YEAR_MONTH: {
      *reinterpret_cast<int64_t*>(col_ptr) = int_val;
      break;
    }
    case kFLOAT: {
      *reinterpret_cast<float*>(col_ptr) = float_val;
      break;
    }
    case kDOUBLE: {
      *reinterpret_cast<double*>(col_ptr) = double_val;
      break;
    }
    default:
      throw std::runtime_error("Unable to serialize type `" + ti.get_type_name() +
                               "` for distributed projection.");
  }
}

size_t get_projected_size(const SQLTypeInfo& ti) {
  return (ti.is_array() || ti.is_geometry() ||
          (ti.is_string() && ti.get_compression() == kENCODING_NONE))
             ? 4
             : ti.get_logical_size();
}

}  // namespace

// The projection layout could contain lazy values, real strings and arrays.
// Leverage the high-level row iteration to retrieve the values and put them
// in the address-space independent buffer which then goes over the network.
void ResultSet::serializeProjection(TSerializedRows& serialized_rows) const {
  moveToBegin();
  ScopeGuard restore_cursor = [this] { moveToBegin(); };
  size_t one_row_size{8};  // Store the index of the row for now, although it's
                           // redundant since we only serialize non-empty entries.

  auto proj_query_mem_desc = query_mem_desc_;
  proj_query_mem_desc.setQueryDescriptionType(QueryDescriptionType::Projection);
  proj_query_mem_desc.setHasKeylessHash(false);
  proj_query_mem_desc.resetGroupColWidths({8});
  proj_query_mem_desc.clearTargetGroupbyIndices();
  proj_query_mem_desc.clearSlotInfo();

  // Note: When projecting columns, floats are serialized in 4 bytes as opposed to 8 bytes
  // coming from the executor. For now we add an override.
  proj_query_mem_desc.setForceFourByteFloat(true);

  // When projecting geo, ensure we return GeoTargetValue and not a string
  const auto cur_geo_return_type = getGeoReturnType();
  ScopeGuard restore_geo_return_type = [this, &cur_geo_return_type] {
    geo_return_type_ = cur_geo_return_type;
  };
  geo_return_type_ = GeoReturnType::GeoTargetValuePtr;

  for (size_t i = 0; i < colCount(); ++i) {
    const auto ti = getColType(i);
    const int8_t logical_size = get_projected_size(ti);
    proj_query_mem_desc.addColSlotInfo({std::make_tuple(logical_size, logical_size)});
    one_row_size += logical_size;
  }
  std::unique_ptr<int8_t[]> serialized_storage(new int8_t[one_row_size * entryCount()]);
  auto row_ptr = serialized_storage.get();
  size_t row_count{0};
  std::vector<std::string> varlen_buffer;
  bool done = false;
  auto do_work = [this, &row_ptr, &varlen_buffer, &one_row_size, &row_count, &done]() {
    const auto crt_row = getNextRow(false, false);
    if (crt_row.empty()) {
      done = true;
      return;
    }
    CHECK_EQ(colCount(), crt_row.size());
    *reinterpret_cast<int64_t*>(row_ptr) = row_count;
    auto col_ptr = row_ptr + 8;
    for (size_t i = 0; i < colCount(); ++i) {
      const auto ti = getColType(i);
      serialize_projected_column(col_ptr, varlen_buffer, crt_row[i], ti);
      col_ptr += get_projected_size(ti);
    }
    ++row_count;
    row_ptr += one_row_size;
  };
  if (g_enable_non_kernel_time_query_interrupt) {
    auto executor = query_mem_desc_.getExecutor();
    if (!executor) {
      executor = Executor::getExecutor(Executor::UNITARY_EXECUTOR_ID).get();
    }
    CHECK(executor);
    while (!done) {
      if (UNLIKELY((row_count & 0xFFFF) == 0 &&
                   executor->checkNonKernelTimeInterrupted())) {
        throw QueryExecutionError(ErrorCode::INTERRUPTED);
      }
      do_work();
    }
  } else {
    while (!done) {
      do_work();
    }
  }
  proj_query_mem_desc.setEntryCount(row_count);
  std::string temp_buffer = std::string(
      reinterpret_cast<const char*>(serialized_storage.get()), one_row_size * row_count);
  package_buffers(temp_buffer, serialized_rows);

  serialized_rows.descriptor = QueryMemoryDescriptor::toThrift(proj_query_mem_desc);
  serialized_rows.targets = ThriftSerializers::target_infos_to_thrift(targets_);
  serialized_rows.varlen_buffer.swap(varlen_buffer);
  return;
}

static constexpr size_t TEST_BLOCK_SIZE = 2000;
static const char testblock[TEST_BLOCK_SIZE]{};

inline bool is_block_all_zeros(const int8_t* block, size_t block_size) {
  size_t crt_offset = 0;

  while (static_cast<int>(crt_offset * TEST_BLOCK_SIZE) <
         static_cast<int>(block_size - TEST_BLOCK_SIZE)) {
    if (memcmp(testblock, block + crt_offset * TEST_BLOCK_SIZE, TEST_BLOCK_SIZE)) {
      return false;
    }
    ++crt_offset;
  }

  for (size_t i = crt_offset * TEST_BLOCK_SIZE; i < block_size; i++) {
    if (block[i] != 0) {
      return false;
    }
  }
  return true;
}

void ResultSet::serializeVarlenAggColumn(int8_t* buf,
                                         std::vector<std::string>& varlen_buffer) const {
  auto entry_count = query_mem_desc_.getEntryCount();
  CHECK_GT(entry_count, size_t(0));

  CHECK(!query_mem_desc_.didOutputColumnar());

  // When projecting geo, ensure we return GeoTargetValue and not a string
  const auto cur_geo_return_type = getGeoReturnType();
  ScopeGuard restore_geo_return_type = [this, &cur_geo_return_type] {
    geo_return_type_ = cur_geo_return_type;
  };
  geo_return_type_ = GeoReturnType::GeoTargetValuePtr;

  if (query_mem_desc_.getQueryDescriptionType() ==
      QueryDescriptionType::NonGroupedAggregate) {
    throw std::runtime_error(
        "Projection of variable length aggregates without a group by is not yet "
        "supported in Distributed mode");
  } else {
    for (size_t i = 0; i < entry_count; ++i) {
      if (storage_->isEmptyEntry(i)) {
        continue;
      }

      const auto key_bytes = get_key_bytes_rowwise(query_mem_desc_);
      const auto key_bytes_with_padding = align_to_int64(key_bytes);
      auto target_ptr = row_ptr_rowwise(buf, query_mem_desc_, i) + key_bytes_with_padding;

      const auto& col_slot_context = query_mem_desc_.getColSlotContext();

      size_t target_slot_idx = 0;
      for (size_t target_logical_idx = 0; target_logical_idx < targets_.size();
           ++target_logical_idx) {
        const auto& target_info = targets_[target_logical_idx];
        const auto& slots_for_col = col_slot_context.getSlotsForCol(target_logical_idx);

        if (target_info.is_agg && target_info.sql_type.is_varlen()) {
          auto compact_sz1 = query_mem_desc_.getPaddedSlotWidthBytes(target_slot_idx);

          int8_t* ptr2{nullptr};
          int8_t compact_sz2{0};
          if (!target_info.sql_type.is_geometry()) {
            ptr2 = const_cast<int8_t*>(target_ptr) + compact_sz1;
            compact_sz2 = query_mem_desc_.getPaddedSlotWidthBytes(target_slot_idx + 1);
          }

          int32_t col_ptr = -1;
          serialize_projected_column(
              reinterpret_cast<int8_t*>(&col_ptr),
              varlen_buffer,
              target_info.sql_type.is_geometry()
                  ? makeGeoTargetValue(
                        target_ptr, target_slot_idx, target_info, target_logical_idx, i)
                  : makeVarlenTargetValue(target_ptr,
                                          compact_sz1,
                                          ptr2,
                                          compact_sz2,
                                          target_info,
                                          target_logical_idx,
                                          false,
                                          i),
              target_info.sql_type);

          auto crt_target_ptr = target_ptr;
          for (size_t crt_slot_idx = slots_for_col.front();
               crt_slot_idx < slots_for_col.back() + 1;
               crt_slot_idx += 2) {
            // Replace the entire slot with the ptr offset
            // Note that targets with more than 2 slots (currently, only geo targets) will
            // store subsequent slot-pair values in the next slot in the serialized varlen
            // buffer. Simply increment the column ptr by 1 for each slot pair.
            const size_t serialized_varlen_offset = (crt_slot_idx - target_slot_idx) / 2;
            auto crt_compact_sz = query_mem_desc_.getPaddedSlotWidthBytes(crt_slot_idx);

            switch (crt_compact_sz) {
              case 4:
                *(reinterpret_cast<int32_t*>(crt_target_ptr)) =
                    static_cast<int32_t>(col_ptr) + serialized_varlen_offset;
                break;
              case 8:
                *(reinterpret_cast<int64_t*>(crt_target_ptr)) =
                    static_cast<int64_t>(col_ptr) + serialized_varlen_offset;
                break;
              default:
                UNREACHABLE() << "Invalid size for varlen pointer in aggregate buffer "
                                 "serialization.";
            }

            crt_target_ptr = crt_target_ptr +
                             query_mem_desc_.getPaddedSlotWidthBytes(crt_slot_idx) +
                             query_mem_desc_.getPaddedSlotWidthBytes(crt_slot_idx + 1);
          }
        }

        target_ptr = advance_target_ptr_row_wise(
            target_ptr, target_info, target_slot_idx, query_mem_desc_, false);
        target_slot_idx = slots_for_col.back() + 1;
      }
    }
  }
}

void ResultSet::serializeCountDistinctColumns(TSerializedRows& serialized_rows) const {
  CountDistinctSet count_distinct_active_buffer_set;
  // If the count distinct query ran on GPU, all bitmaps come from a single,
  // contiguous buffer which needs to be skipped since the beginning of the first
  // logical bitmap buffer is the same as this contiguous buffer.
  const auto bitmap_pool_buffers = std::count_if(
      row_set_mem_owner_->count_distinct_bitmaps_.begin(),
      row_set_mem_owner_->count_distinct_bitmaps_.end(),
      [](const RowSetMemoryOwner::CountDistinctBitmapBuffer& count_distinct_buffer) {
        return !count_distinct_buffer.physical_buffer;
      });
  // find and track active CountDistinctBuffers still in the current resultset
  create_active_buffer_set(count_distinct_active_buffer_set);
  size_t added_bitmaps = 0;
  size_t reviewed_bitmaps = 0;
  size_t zero_block_count = 0;
  for (const auto& bitmap : row_set_mem_owner_->count_distinct_bitmaps_) {
    reviewed_bitmaps++;
    if (bitmap_pool_buffers && bitmap.physical_buffer) {
      continue;
    }
    // check bit map is in current active set
    const auto it = count_distinct_active_buffer_set.find(
        reinterpret_cast<const int64_t>(bitmap.ptr));
    if (it == count_distinct_active_buffer_set.end()) {
      // not an active buffer
      continue;
    }

    // check if bitmap is all zero, don't transport zero buffers rebuild on other side
    if (is_block_all_zeros(bitmap.ptr, bitmap.size)) {
      zero_block_count++;
      continue;
    }
    added_bitmaps++;
    TCountDistinctSet thrift_bitmap;
    thrift_bitmap.type = TCountDistinctImplType::Bitmap;
    thrift_bitmap.storage.__set_bitmap(
        std::string(reinterpret_cast<const char*>(bitmap.ptr), bitmap.size));
    thrift_bitmap.remote_ptr = reinterpret_cast<const int64_t>(bitmap.ptr);
    serialized_rows.count_distinct_sets.emplace_back(thrift_bitmap);
  }
  if (reviewed_bitmaps) {
    LOG(INFO) << "Serialization loop processed " << reviewed_bitmaps << " items"
              << ". Total to be serialized " << added_bitmaps
              << ". Number of zero blocks " << zero_block_count;
  }
  for (const auto sparse_set : row_set_mem_owner_->count_distinct_sets_) {
    using SparseSet = std::set<int64_t>;
    TCountDistinctSet thrift_sparse_set;
    thrift_sparse_set.type = TCountDistinctImplType::UnorderedSet;
    thrift_sparse_set.storage.__set_sparse_set(
        SparseSet(sparse_set->cbegin(), sparse_set->cend()));
    thrift_sparse_set.remote_ptr = reinterpret_cast<const int64_t>(sparse_set);
    serialized_rows.count_distinct_sets.emplace_back(thrift_sparse_set);
  }
}

void ResultSet::create_active_buffer_set(
    CountDistinctSet& count_distinct_active_buffer_set) const {
  // this function is only interested in distinct targets so lets short circuit
  size_t distinct_count = 0;

  for (size_t target_idx = 0; target_idx < storage_->targets_.size(); ++target_idx) {
    const auto& agg_info = storage_->targets_[target_idx];
    if (is_distinct_target(agg_info)) {
      distinct_count++;
    }
  }
  if (distinct_count == 0) {
    return;
  }

  if (query_mem_desc_.didOutputColumnar()) {
    std::vector<std::pair<size_t, size_t>> distinct_details;
    for (size_t i = 0; i < query_mem_desc_.getEntryCount(); ++i) {
      const auto storage_lookup_result = StorageLookupResult{storage_.get(), i, 0};
      const auto storage = storage_lookup_result.storage_ptr;

      const auto buff = storage->buff_;
      CHECK(buff);

      size_t agg_col_idx = 0;
      auto crt_col_ptr = get_cols_ptr(buff, storage->query_mem_desc_);

      // gather offsets of count buffers from first row
      if (i == 0) {
        int8_t* current_target_ptr = crt_col_ptr;
        for (size_t target_idx = 0; target_idx < storage_->targets_.size();
             ++target_idx) {
          const auto& agg_info = storage_->targets_[target_idx];
          if (is_distinct_target(agg_info)) {
            // TODO: rename
            auto ref_ptr = getDistinctBufferRefFromBufferRowwise(crt_col_ptr, agg_info);
            if (ref_ptr != int64_t{-1}) {
              count_distinct_active_buffer_set.emplace(ref_ptr);
            }
            // capture the target and the offset from last distinct
            distinct_details.emplace_back(
                std::make_pair(target_idx, crt_col_ptr - current_target_ptr));
            current_target_ptr = crt_col_ptr;
          }
          crt_col_ptr = advance_target_ptr_col_wise(crt_col_ptr,
                                                    agg_info,
                                                    agg_col_idx,
                                                    query_mem_desc_,
                                                    separate_varlen_storage_valid_);
          agg_col_idx =
              advance_slot(agg_col_idx, agg_info, separate_varlen_storage_valid_);
        }
      } else {
        for (auto target_details : distinct_details) {
          const auto& agg_info = storage_->targets_[target_details.first];
          crt_col_ptr += target_details.second;

          auto ref_ptr = getDistinctBufferRefFromBufferRowwise(crt_col_ptr, agg_info);
          if (ref_ptr != int64_t{-1}) {
            count_distinct_active_buffer_set.emplace(ref_ptr);
          }
        }
      }
    }
  } else {
    std::vector<std::pair<size_t, size_t>> distinct_details;
    for (size_t i = 0; i < query_mem_desc_.getEntryCount(); ++i) {
      const auto storage_lookup_result = StorageLookupResult{storage_.get(), i, 0};
      const auto storage = storage_lookup_result.storage_ptr;
      const auto local_entry_idx = storage_lookup_result.fixedup_entry_idx;

      const auto buff = storage->buff_;
      CHECK(buff);

      size_t agg_col_idx = 0;
      int8_t* rowwise_target_ptr{nullptr};
      int8_t* keys_ptr{nullptr};

      keys_ptr = row_ptr_rowwise(buff, query_mem_desc_, local_entry_idx);
      const auto key_bytes_with_padding =
          align_to_int64(get_key_bytes_rowwise(query_mem_desc_));
      rowwise_target_ptr = keys_ptr + key_bytes_with_padding;

      // gather offsets of count buffers from first row
      if (i == 0) {
        int8_t* current_target_ptr = rowwise_target_ptr;
        for (size_t target_idx = 0; target_idx < storage_->targets_.size();
             ++target_idx) {
          const auto& agg_info = storage_->targets_[target_idx];
          if (is_distinct_target(agg_info)) {
            auto ref_ptr =
                getDistinctBufferRefFromBufferRowwise(rowwise_target_ptr, agg_info);
            if (ref_ptr != int64_t{-1}) {
              count_distinct_active_buffer_set.emplace(ref_ptr);
            }
            // capture the target and the offset from last distinct
            distinct_details.emplace_back(
                std::make_pair(target_idx, rowwise_target_ptr - current_target_ptr));
            current_target_ptr = rowwise_target_ptr;
          }
          rowwise_target_ptr =
              advance_target_ptr_row_wise(rowwise_target_ptr,
                                          agg_info,
                                          agg_col_idx,
                                          query_mem_desc_,
                                          separate_varlen_storage_valid_);
          agg_col_idx =
              advance_slot(agg_col_idx, agg_info, separate_varlen_storage_valid_);
        }
      } else {
        for (auto target_details : distinct_details) {
          const auto& agg_info = storage_->targets_[target_details.first];
          rowwise_target_ptr += target_details.second;

          auto ref_ptr =
              getDistinctBufferRefFromBufferRowwise(rowwise_target_ptr, agg_info);
          if (ref_ptr != int64_t{-1}) {
            count_distinct_active_buffer_set.emplace(ref_ptr);
          }
        }
      }
    }
  }
}

// return the count distinct ref ptr for rowise  ( return -1 if not a count distinct
// field)
int64_t ResultSet::getDistinctBufferRefFromBufferRowwise(
    int8_t* rowwise_target_ptr,
    const TargetInfo& target_info) const {
  CHECK(is_distinct_target(target_info));
  auto count_distinct_ptr_ptr = reinterpret_cast<int64_t*>(rowwise_target_ptr);
  const auto remote_ptr = *count_distinct_ptr_ptr;
  if (remote_ptr) {
    return remote_ptr;
  }
  return int64_t{-1};
}

std::unique_ptr<ResultSet> ResultSet::unserialize(const TSerializedRows& serialized_rows,
                                                  const Executor* executor) {
  if (!serialized_rows.explanation.empty()) {
    return std::make_unique<ResultSet>(serialized_rows.explanation);
  }

  const auto target_infos =
      ThriftSerializers::target_infos_from_thrift(serialized_rows.targets);
  auto query_mem_desc = QueryMemoryDescriptor(serialized_rows.descriptor);
  CHECK(executor);
  auto row_set_mem_owner = executor->getRowSetMemoryOwner();
  CHECK(row_set_mem_owner);
  auto result_set = std::make_unique<ResultSet>(target_infos,
                                                ExecutorDeviceType::CPU,
                                                query_mem_desc,
                                                row_set_mem_owner,
                                                executor->blockSize(),
                                                executor->gridSize());
  if (query_mem_desc.getEntryCount()) {
    auto storage = result_set->allocateStorage(serialized_rows.target_init_vals);
    auto storage_buff = storage->getUnderlyingBuffer();
    unpackage_buffers(storage_buff, serialized_rows);
    result_set->unserializeCountDistinctColumns(serialized_rows);
  }
  result_set->separate_varlen_storage_valid_ = true;
  result_set->serialized_varlen_buffer_.emplace_back(
      std::move(serialized_rows.varlen_buffer));
  return result_set;
}

namespace {
size_t calculate_count_distinct_bitmap_size_sum(const TSerializedRows& serialized_rows) {
  size_t sum = 0;
  for (const auto& count_distinct_set : serialized_rows.count_distinct_sets) {
    CHECK(count_distinct_set.remote_ptr);
    if (count_distinct_set.type == TCountDistinctImplType::Bitmap) {
      CHECK(!count_distinct_set.storage.bitmap.empty());
      sum += count_distinct_set.storage.bitmap.size();
    }
  }
  return sum;
}
}  // end namespace

void ResultSet::unserializeCountDistinctColumns(const TSerializedRows& serialized_rows) {
  auto const count_distinct_bitmap_total_size =
      calculate_count_distinct_bitmap_size_sum(serialized_rows);
  // `allocator_idx` and `leaf_idx` may not match, but it's intended
  // because it's better to avoid passing `leaf_idx` throughout its related functions
  auto const allocator_idx = row_set_mem_owner_->AddCountDistinctBufferFastAllocator(
      count_distinct_bitmap_total_size);
  if (count_distinct_bitmap_total_size > 0) {
    CHECK(allocator_idx);
    CHECK_GT(*allocator_idx, 0);
  }
  for (const auto& count_distinct_set : serialized_rows.count_distinct_sets) {
    switch (count_distinct_set.type) {
      case TCountDistinctImplType::Bitmap: {
        const auto bitmap_byte_sz = count_distinct_set.storage.bitmap.size();
        auto count_distinct_buffer = row_set_mem_owner_->fastAllocateCountDistinctBuffer(
            bitmap_byte_sz, *allocator_idx);
        memcpy(
            count_distinct_buffer, &count_distinct_set.storage.bitmap[0], bitmap_byte_sz);
        storage_->addCountDistinctSetPointerMapping(
            count_distinct_set.remote_ptr,
            reinterpret_cast<int64_t>(count_distinct_buffer));
        break;
      }
      case TCountDistinctImplType::UnorderedSet: {
        auto count_distinct_sparse_set =
            new CountDistinctSet(count_distinct_set.storage.sparse_set.cbegin(),
                                 count_distinct_set.storage.sparse_set.cend());
        row_set_mem_owner_->addCountDistinctSet(count_distinct_sparse_set);
        storage_->addCountDistinctSetPointerMapping(
            count_distinct_set.remote_ptr,
            reinterpret_cast<int64_t>(count_distinct_sparse_set));
        break;
      }
      default:
        CHECK(false);
    }
  }
  // Just because set is empty doesnt mean there are not zero results to be recreated
  // need to check for a column containg count distinct values
  // look through the resultset to check if there are actualy any distinct columns
  // before doing this
  for (size_t target_idx = 0; target_idx < storage_->targets_.size(); ++target_idx) {
    const auto& target_info = storage_->targets_[target_idx];
    if (is_distinct_target(target_info)) {
      fixupCountDistinctPointers();
      break;
    }
  }
}

void ResultSet::fixupCountDistinctPointers() {
  if (query_mem_desc_.getEntryCount() > 100000) {
    const size_t worker_count = cpu_threads();
    std::vector<std::future<void>> fixup_threads;
    for (size_t
             i = 0,
             start_entry = 0,
             stride = (query_mem_desc_.getEntryCount() + worker_count - 1) / worker_count;
         i < worker_count && start_entry < query_mem_desc_.getEntryCount();
         ++i, start_entry += stride) {
      const auto end_entry =
          std::min(start_entry + stride, query_mem_desc_.getEntryCount());
      fixup_threads.push_back(std::async(
          std::launch::async,
          [this](const size_t start, const size_t end) {
            for (size_t i = start; i < end; ++i) {
              getRowAt(i, false, false, true);
            }
          },
          start_entry,
          end_entry));
    }
    for (auto& child : fixup_threads) {
      child.get();
    }
  } else {
    for (size_t i = 0; i < query_mem_desc_.getEntryCount(); ++i) {
      getRowAt(i, false, false, true);
    }
  }
  decltype(storage_->count_distinct_sets_mapping_)().swap(
      storage_->count_distinct_sets_mapping_);
}
