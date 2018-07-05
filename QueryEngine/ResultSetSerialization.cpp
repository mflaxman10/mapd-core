#include "../MapDServer.h"
#include "Execute.h"
#include "GroupByAndAggregate.h"
#include "ResultSet.h"
#include "Shared/mapd_shared_ptr.h"
#include "Shared/scope.h"
#include "gen-cpp/serialized_result_set_types.h"

#include <thrift/protocol/TBinaryProtocol.h>
#include <thrift/transport/TBufferTransports.h>
#include <boost/smart_ptr/make_shared.hpp>

#include <future>

namespace {

#define THRIFT_LAYOUT_CASE(layout)  \
  case GroupByColRangeType::layout: \
    return TResultSetLayout::layout;

TResultSetLayout::type layout_to_thrift(const GroupByColRangeType layout) {
  switch (layout) {
    THRIFT_LAYOUT_CASE(OneColKnownRange)
    THRIFT_LAYOUT_CASE(MultiColPerfectHash)
    THRIFT_LAYOUT_CASE(MultiCol)
    THRIFT_LAYOUT_CASE(Projection)
    THRIFT_LAYOUT_CASE(Scan)
    default:
      CHECK(false);
  }
  abort();
}

#undef THRIFT_LAYOUT_CASE

#define UNTHRIFT_LAYOUT_CASE(layout) \
  case TResultSetLayout::layout:     \
    return GroupByColRangeType::layout;

GroupByColRangeType layout_from_thrift(const TResultSetLayout::type layout) {
  switch (layout) {
    UNTHRIFT_LAYOUT_CASE(OneColKnownRange)
    UNTHRIFT_LAYOUT_CASE(MultiColPerfectHash)
    UNTHRIFT_LAYOUT_CASE(MultiCol)
    UNTHRIFT_LAYOUT_CASE(Projection)
    UNTHRIFT_LAYOUT_CASE(Scan)
    default:
      CHECK(false);
  }
  abort();
}

#undef UNTHRIFT_LAYOUT_CASE

#define THRIFT_AGGKIND_CASE(kind) \
  case k##kind:                   \
    return TAggKind::kind;

TAggKind::type agg_kind_to_thrift(const SQLAgg agg) {
  switch (agg) {
    THRIFT_AGGKIND_CASE(AVG)
    THRIFT_AGGKIND_CASE(COUNT)
    THRIFT_AGGKIND_CASE(MAX)
    THRIFT_AGGKIND_CASE(MIN)
    THRIFT_AGGKIND_CASE(SUM)
    THRIFT_AGGKIND_CASE(APPROX_COUNT_DISTINCT)
    THRIFT_AGGKIND_CASE(LAST_SAMPLE)
    default:
      CHECK(false);
  }
  abort();
}

#undef THRIFT_AGGKIND_CASE

#define UNTHRIFT_AGGKIND_CASE(kind) \
  case TAggKind::kind:              \
    return k##kind;

SQLAgg agg_kind_from_thrift(const TAggKind::type agg) {
  switch (agg) {
    UNTHRIFT_AGGKIND_CASE(AVG)
    UNTHRIFT_AGGKIND_CASE(COUNT)
    UNTHRIFT_AGGKIND_CASE(MAX)
    UNTHRIFT_AGGKIND_CASE(MIN)
    UNTHRIFT_AGGKIND_CASE(SUM)
    UNTHRIFT_AGGKIND_CASE(APPROX_COUNT_DISTINCT)
    UNTHRIFT_AGGKIND_CASE(LAST_SAMPLE)
    default:
      CHECK(false);
  }
  abort();
}

#undef UNTHRIFT_AGGKIND_CASE

TTypeInfo type_info_to_thrift(const SQLTypeInfo& ti) {
  TTypeInfo thrift_ti;
  thrift_ti.type =
      ti.is_array() ? type_to_thrift(ti.get_elem_type()) : type_to_thrift(ti);
  thrift_ti.encoding = encoding_to_thrift(ti);
  thrift_ti.nullable = !ti.get_notnull();
  thrift_ti.is_array = ti.is_array();
  thrift_ti.precision = ti.get_precision();
  // TODO: Fixed length array: need to pass array size in TTypeInfo, save array size in thrift scale for now
  thrift_ti.scale = ti.is_array() ? ti.get_size() : ti.get_scale();
  thrift_ti.comp_param = ti.get_comp_param();
  return thrift_ti;
}

bool takes_arg(const TargetInfo& target_info) {
  return target_info.is_agg &&
         (target_info.agg_kind != kCOUNT || is_distinct_target(target_info));
}

TTargetInfo target_info_to_thrift(const TargetInfo& target_info) {
  TTargetInfo thrift_target_info;
  thrift_target_info.is_agg = target_info.is_agg;
  thrift_target_info.kind = agg_kind_to_thrift(target_info.agg_kind);
  thrift_target_info.type = type_info_to_thrift(target_info.sql_type);
  thrift_target_info.arg_type = takes_arg(target_info)
                                    ? type_info_to_thrift(target_info.agg_arg_type)
                                    : thrift_target_info.type;
  thrift_target_info.skip_nulls = target_info.skip_null_val;
  thrift_target_info.is_distinct = target_info.is_distinct;
  return thrift_target_info;
}

TargetInfo target_info_from_thrift(const TTargetInfo& thrift_target_info) {
  TargetInfo target_info;
  target_info.is_agg = thrift_target_info.is_agg;
  target_info.agg_kind = agg_kind_from_thrift(thrift_target_info.kind);
  target_info.sql_type = type_info_from_thrift(thrift_target_info.type);
  target_info.is_distinct = thrift_target_info.is_distinct;
  target_info.agg_arg_type = takes_arg(target_info)
                                 ? type_info_from_thrift(thrift_target_info.arg_type)
                                 : SQLTypeInfo(kNULLT, false);
  target_info.skip_null_val = thrift_target_info.skip_nulls;
  return target_info;
}

std::vector<TTargetInfo> target_infos_to_thrift(const std::vector<TargetInfo>& targets) {
  std::vector<TTargetInfo> thrift_targets;
  for (const auto& target_info : targets) {
    thrift_targets.push_back(target_info_to_thrift(target_info));
  }
  return thrift_targets;
}

std::vector<TargetInfo> target_infos_from_thrift(
    const std::vector<TTargetInfo>& thrift_targets) {
  std::vector<TargetInfo> targets;
  for (const auto& thrift_target_info : thrift_targets) {
    targets.push_back(target_info_from_thrift(thrift_target_info));
    if (targets.back().agg_kind == kLAST_SAMPLE &&
        targets.back().sql_type.get_type() == kTEXT &&
        targets.back().sql_type.get_compression() == kENCODING_NONE) {
      throw std::runtime_error(
          "Serializing none encoded string columns inside a LAST_SAMPLE aggregate is "
          "currently not supported.");
    }
  }
  return targets;
}

#define THRIFT_COUNTDESCRIPTORIMPL_CASE(kind) \
  case CountDistinctImplType::kind:           \
    return TCountDistinctImplType::kind;

TCountDistinctImplType::type count_distinct_impl_type_to_thrift(
    const CountDistinctImplType impl_type) {
  switch (impl_type) {
    THRIFT_COUNTDESCRIPTORIMPL_CASE(Invalid)
    THRIFT_COUNTDESCRIPTORIMPL_CASE(Bitmap)
    THRIFT_COUNTDESCRIPTORIMPL_CASE(StdSet)
    default:
      CHECK(false);
  }
  abort();
}

#undef THRIFT_COUNTDESCRIPTORIMPL_CASE

TCountDistinctDescriptor count_distinct_descriptor_to_thrift(
    const CountDistinctDescriptor& count_distinct_descriptor) {
  TCountDistinctDescriptor thrift_count_distinct_descriptor;
  thrift_count_distinct_descriptor.impl_type =
      count_distinct_impl_type_to_thrift(count_distinct_descriptor.impl_type_);
  thrift_count_distinct_descriptor.min_val = count_distinct_descriptor.min_val;
  thrift_count_distinct_descriptor.bitmap_sz_bits =
      count_distinct_descriptor.bitmap_sz_bits;
  thrift_count_distinct_descriptor.approximate = count_distinct_descriptor.approximate;
  thrift_count_distinct_descriptor.device_type =
      count_distinct_descriptor.device_type == ExecutorDeviceType::GPU ? TDeviceType::GPU
                                                                       : TDeviceType::CPU;
  thrift_count_distinct_descriptor.sub_bitmap_count =
      count_distinct_descriptor.sub_bitmap_count;
  return thrift_count_distinct_descriptor;
}

#define UNTHRIFT_COUNTDESCRIPTORIMPL_CASE(kind) \
  case TCountDistinctImplType::kind:            \
    return CountDistinctImplType::kind;

CountDistinctImplType count_distinct_impl_type_from_thrift(
    const TCountDistinctImplType::type impl_type) {
  switch (impl_type) {
    UNTHRIFT_COUNTDESCRIPTORIMPL_CASE(Invalid)
    UNTHRIFT_COUNTDESCRIPTORIMPL_CASE(Bitmap)
    UNTHRIFT_COUNTDESCRIPTORIMPL_CASE(StdSet)
    default:
      CHECK(false);
  }
  abort();
}

#undef UNTHRIFT_COUNTDESCRIPTORIMPL_CASE

CountDistinctDescriptor count_distinct_descriptor_from_thrift(
    const TCountDistinctDescriptor& thrift_count_distinct_descriptor) {
  CountDistinctDescriptor count_distinct_descriptor;
  count_distinct_descriptor.impl_type_ =
      count_distinct_impl_type_from_thrift(thrift_count_distinct_descriptor.impl_type);
  count_distinct_descriptor.min_val = thrift_count_distinct_descriptor.min_val;
  count_distinct_descriptor.bitmap_sz_bits =
      thrift_count_distinct_descriptor.bitmap_sz_bits;
  count_distinct_descriptor.approximate = thrift_count_distinct_descriptor.approximate;
  count_distinct_descriptor.device_type =
      thrift_count_distinct_descriptor.device_type == TDeviceType::GPU
          ? ExecutorDeviceType::GPU
          : ExecutorDeviceType::CPU;
  count_distinct_descriptor.sub_bitmap_count =
      thrift_count_distinct_descriptor.sub_bitmap_count;
  return count_distinct_descriptor;
}

TResultSetBufferDescriptor query_mem_desc_to_thrift(
    const QueryMemoryDescriptor& query_mem_desc) {
  TResultSetBufferDescriptor thrift_query_mem_desc;
  thrift_query_mem_desc.layout = layout_to_thrift(query_mem_desc.hash_type);
  thrift_query_mem_desc.keyless = query_mem_desc.keyless_hash;
  thrift_query_mem_desc.entry_count = query_mem_desc.entry_count;
  thrift_query_mem_desc.idx_target_as_key = query_mem_desc.idx_target_as_key;
  thrift_query_mem_desc.init_val = query_mem_desc.init_val;
  thrift_query_mem_desc.min_val = query_mem_desc.min_val;
  thrift_query_mem_desc.max_val = query_mem_desc.max_val;
  thrift_query_mem_desc.bucket = query_mem_desc.bucket;
  thrift_query_mem_desc.force_4byte_float = query_mem_desc.force_4byte_float_;
  for (const auto group_col_width : query_mem_desc.group_col_widths) {
    thrift_query_mem_desc.group_col_widths.push_back(group_col_width);
  }
#ifdef ENABLE_KEY_COMPACTION
  thrift_query_mem_desc.key_bytewidth = query_mem_desc.group_col_compact_width;
#endif  // ENABLE_KEY_COMPACTION
  for (const auto& agg_col_width : query_mem_desc.agg_col_widths) {
    TColWidths col_widths;
    col_widths.actual = agg_col_width.actual;
    col_widths.compact = agg_col_width.compact;
    thrift_query_mem_desc.agg_col_widths.emplace_back(col_widths);
  }
  for (const auto target_groupby_index : query_mem_desc.target_groupby_indices) {
    thrift_query_mem_desc.target_groupby_indices.push_back(target_groupby_index);
  }
  for (const auto& count_distinct_descriptor :
       query_mem_desc.count_distinct_descriptors_) {
    thrift_query_mem_desc.count_distinct_descriptors.push_back(
        count_distinct_descriptor_to_thrift(count_distinct_descriptor));
  }
  return thrift_query_mem_desc;
}

QueryMemoryDescriptor query_mem_desc_from_thrift(
    const TResultSetBufferDescriptor& thrift_query_mem_desc) {
  QueryMemoryDescriptor query_mem_desc{};
  query_mem_desc.hash_type = layout_from_thrift(thrift_query_mem_desc.layout);
  query_mem_desc.keyless_hash = thrift_query_mem_desc.keyless;
  query_mem_desc.interleaved_bins_on_gpu = false;
  query_mem_desc.entry_count = thrift_query_mem_desc.entry_count;
  query_mem_desc.entry_count_small = 0;
  query_mem_desc.idx_target_as_key = thrift_query_mem_desc.idx_target_as_key;
  query_mem_desc.init_val = thrift_query_mem_desc.init_val;
  query_mem_desc.min_val = thrift_query_mem_desc.min_val;
  query_mem_desc.max_val = thrift_query_mem_desc.max_val;
  query_mem_desc.bucket = thrift_query_mem_desc.bucket;
  query_mem_desc.force_4byte_float_ = thrift_query_mem_desc.force_4byte_float;
  for (const auto group_col_width : thrift_query_mem_desc.group_col_widths) {
    query_mem_desc.group_col_widths.push_back(group_col_width);
  }
#ifdef ENABLE_KEY_COMPACTION
  query_mem_desc.group_col_compact_width = thrift_query_mem_desc.key_bytewidth;
#endif  // ENABLE_KEY_COMPACTION
  for (const auto& agg_col_width : thrift_query_mem_desc.agg_col_widths) {
    query_mem_desc.agg_col_widths.emplace_back(
        ColWidths{static_cast<int8_t>(agg_col_width.actual),
                  static_cast<int8_t>(agg_col_width.compact)});
  }
  for (const auto target_groupby_index : thrift_query_mem_desc.target_groupby_indices) {
    query_mem_desc.target_groupby_indices.push_back(target_groupby_index);
  }
  for (const auto& thrift_count_distinct_descriptor :
       thrift_query_mem_desc.count_distinct_descriptors) {
    query_mem_desc.count_distinct_descriptors_.push_back(
        count_distinct_descriptor_from_thrift(thrift_count_distinct_descriptor));
  }
  return query_mem_desc;
}

}  // namespace

std::string ResultSet::serialize() const {
  if (!just_explain_ && (query_mem_desc_.hash_type == GroupByColRangeType::Projection ||
                         !permutation_.empty())) {
    return serializeProjection();
  }
  auto buffer = mapd::make_shared<apache::thrift::transport::TMemoryBuffer>();
  auto proto = mapd::make_shared<apache::thrift::protocol::TBinaryProtocol>(buffer);
  TSerializedRows serialized_rows;
  if (!just_explain_) {
    if (storage_) {
      const auto storage_buffer =
          reinterpret_cast<const char*>(storage_->getUnderlyingBuffer());
      serialized_rows.buffer = std::string(
          storage_buffer, storage_->query_mem_desc_.getBufferSizeBytes(device_type_));
      serialized_rows.target_init_vals = storage_->target_init_vals_;
      serializeCountDistinctColumns(serialized_rows);
    }
    serialized_rows.descriptor = query_mem_desc_to_thrift(query_mem_desc_);
    serialized_rows.targets = target_infos_to_thrift(targets_);
  } else {
    serialized_rows.explanation = explanation_;
  }
  serialized_rows.write(proto.get());
  return buffer->getBufferAsString();
}

namespace {

void serialize_projected_column(int8_t* col_ptr,
                                std::vector<std::string>& none_encoded_strings,
                                const TargetValue& tv,
                                const SQLTypeInfo& ti) {
  if (ti.is_string() && ti.get_compression() == kENCODING_NONE) {
    const auto scalar_tv = boost::get<ScalarTargetValue>(&tv);
    CHECK(scalar_tv);
    const auto nullable_str = boost::get<NullableString>(scalar_tv);
    const auto str_p = boost::get<std::string>(nullable_str);
    if (str_p) {
      *reinterpret_cast<int32_t*>(col_ptr) = none_encoded_strings.size();
      none_encoded_strings.push_back(*str_p);
    } else {
      *reinterpret_cast<int32_t*>(col_ptr) = -1;
    }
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
    case kARRAY: {
      throw std::runtime_error(
          "Array in projection not supported yet for distributed queries");
    }
    case kPOINT:
    case kLINESTRING:
    case kPOLYGON:
    case kMULTIPOLYGON: {
      throw std::runtime_error(
          "Geometry projection not supported for distributed queries");
    }
    default:
      CHECK(false);
  }
}

size_t get_projected_size(const SQLTypeInfo& ti) {
  return (ti.is_string() && ti.get_compression() == kENCODING_NONE)
             ? 4
             : ti.get_logical_size();
}

}  // namespace

// The projection layout could contain lazy values, real strings and arrays.
// Leverage the high-level row iteration to retrieve the values and put them
// in the address-space independent buffer which then goes over the network.
std::string ResultSet::serializeProjection() const {
  moveToBegin();
  ScopeGuard restore_cursor = [this] { moveToBegin(); };
  size_t one_row_size{8};  // Store the index of the row for now, although it's
                           // redundant since we only serialize non-empty entries.
  auto proj_query_mem_desc = query_mem_desc_;
  proj_query_mem_desc.hash_type = GroupByColRangeType::Projection;
  proj_query_mem_desc.keyless_hash = false;
  proj_query_mem_desc.output_columnar = false;
  proj_query_mem_desc.group_col_widths = {8};
  proj_query_mem_desc.target_groupby_indices.clear();
  proj_query_mem_desc.agg_col_widths.clear();

  // Note: When projecting columns, floats are serialized in 4 bytes as opposed to 8 bytes
  // coming from the executor. For now we add an override.
  proj_query_mem_desc.force_4byte_float_ = true;
  for (size_t i = 0; i < colCount(); ++i) {
    const auto ti = getColType(i);
    const int8_t logical_size = get_projected_size(ti);
    proj_query_mem_desc.agg_col_widths.emplace_back(
        ColWidths{logical_size, logical_size});
    one_row_size += logical_size;
  }
  std::unique_ptr<int8_t[]> serialized_storage(new int8_t[one_row_size * entryCount()]);
  auto row_ptr = serialized_storage.get();
  size_t row_count{0};
  std::vector<std::string> none_encoded_strings;
  while (true) {
    const auto crt_row = getNextRow(false, false);
    if (crt_row.empty()) {
      break;
    }
    CHECK_EQ(colCount(), crt_row.size());
    *reinterpret_cast<int64_t*>(row_ptr) = row_count;
    auto col_ptr = row_ptr + 8;
    for (size_t i = 0; i < colCount(); ++i) {
      const auto ti = getColType(i);
      serialize_projected_column(col_ptr, none_encoded_strings, crt_row[i], ti);
      col_ptr += get_projected_size(ti);
    }
    ++row_count;
    row_ptr += one_row_size;
  }
  proj_query_mem_desc.entry_count = row_count;
  TSerializedRows serialized_rows;
  serialized_rows.buffer = std::string(
      reinterpret_cast<const char*>(serialized_storage.get()), one_row_size * row_count);
  serialized_rows.descriptor = query_mem_desc_to_thrift(proj_query_mem_desc);
  serialized_rows.targets = target_infos_to_thrift(targets_);
  serialized_rows.none_encoded_strings.swap(none_encoded_strings);
  auto buffer = mapd::make_shared<apache::thrift::transport::TMemoryBuffer>();
  auto proto = mapd::make_shared<apache::thrift::protocol::TBinaryProtocol>(buffer);
  serialized_rows.write(proto.get());
  return buffer->getBufferAsString();
}

#define TEST_BLOCK_SIZE 2000

static const char testblock[TEST_BLOCK_SIZE]{};

inline bool is_block_all_zeros(const int8_t* block, size_t block_size) {
  size_t crt_offset = 0;

  for (; crt_offset < block_size - TEST_BLOCK_SIZE; crt_offset += TEST_BLOCK_SIZE) {
    if (memcmp(testblock, block + crt_offset, TEST_BLOCK_SIZE)) {
      return false;
    }
  }
  for (; crt_offset < block_size; crt_offset++) {
    if (block[crt_offset] != 0) {
      return false;
    }
  }
  return true;
}

void ResultSet::serializeCountDistinctColumns(TSerializedRows& serialized_rows) const {
  BufferSet count_distinct_active_buffer_set;
  // If the count distinct query ran on GPU, all bitmaps come from a single,
  // contiguous buffer which needs to be skipped since the beginning of the first
  // logical bitmap buffer is the same as this contiguous buffer.
  const auto bitmap_pool_buffers = std::count_if(
      row_set_mem_owner_->count_distinct_bitmaps_.begin(),
      row_set_mem_owner_->count_distinct_bitmaps_.end(),
      [](const RowSetMemoryOwner::CountDistinctBitmapBuffer& count_distinct_buffer) {
        return !count_distinct_buffer.system_allocated;
      });

  // find and track active CountDistinctBuffers still in the current resultset
  create_active_buffer_set(count_distinct_active_buffer_set);

  size_t added_bitmaps = 0;
  size_t reviewed_bitmaps = 0;
  size_t zero_block_count = 0;

  for (const auto& bitmap : row_set_mem_owner_->count_distinct_bitmaps_) {
    reviewed_bitmaps++;
    if (bitmap_pool_buffers && bitmap.system_allocated) {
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
    TCountDistinctSet thrift_sparse_set;
    thrift_sparse_set.type = TCountDistinctImplType::StdSet;
    thrift_sparse_set.storage.__set_sparse_set(*sparse_set);
    thrift_sparse_set.remote_ptr = reinterpret_cast<const int64_t>(sparse_set);
    serialized_rows.count_distinct_sets.emplace_back(thrift_sparse_set);
  }
}

void ResultSet::create_active_buffer_set(
    BufferSet& count_distinct_active_buffer_set) const {
  if (query_mem_desc_.output_columnar) {
    LOG(FATAL) << "Trying to serialize leaf results sets, columnar layout not supported "
                  "currently";
  }
  for (size_t i = 0; i < query_mem_desc_.entry_count; ++i) {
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
    for (size_t target_idx = 0; target_idx < storage_->targets_.size(); ++target_idx) {
      const auto& agg_info = storage_->targets_[target_idx];
      auto ref_ptr = getDistinctBufferRefFromBufferRowwise(rowwise_target_ptr, agg_info);
      if (ref_ptr != int64_t{-1}) {
        count_distinct_active_buffer_set.emplace(ref_ptr);
      }
      rowwise_target_ptr = advance_target_ptr(rowwise_target_ptr,
                                              agg_info,
                                              agg_col_idx,
                                              query_mem_desc_,
                                              none_encoded_strings_valid_);

      agg_col_idx = advance_slot(agg_col_idx, agg_info, none_encoded_strings_valid_);
    }
  }
}

// return the count distinct ref ptr for rowise  ( return -1 if not a count distinct
// field)
int64_t ResultSet::getDistinctBufferRefFromBufferRowwise(
    int8_t* rowwise_target_ptr,
    const TargetInfo& target_info) const {
  if (is_distinct_target(target_info)) {
    auto count_distinct_ptr_ptr = reinterpret_cast<int64_t*>(rowwise_target_ptr);
    const auto remote_ptr = *count_distinct_ptr_ptr;
    if (remote_ptr) {
      return remote_ptr;
    }
  }
  return int64_t{-1};
}

std::unique_ptr<ResultSet> ResultSet::unserialize(const std::string& str,
                                                  const Executor* executor) {
  auto buffer_bytes = reinterpret_cast<uint8_t*>(const_cast<char*>(str.data()));
  auto buffer = mapd::make_shared<apache::thrift::transport::TMemoryBuffer>(buffer_bytes,
                                                                            str.size());
  auto proto = mapd::make_shared<apache::thrift::protocol::TBinaryProtocol>(buffer);
  TSerializedRows serialized_rows;
  serialized_rows.read(proto.get());
  if (!serialized_rows.explanation.empty()) {
    return boost::make_unique<ResultSet>(serialized_rows.explanation);
  }
  const auto target_infos = target_infos_from_thrift(serialized_rows.targets);
  auto query_mem_desc = query_mem_desc_from_thrift(serialized_rows.descriptor);
  CHECK(executor);
  auto row_set_mem_owner = executor->getRowSetMemoryOwner();
  CHECK(row_set_mem_owner);
  auto result_set = boost::make_unique<ResultSet>(
      target_infos, ExecutorDeviceType::CPU, query_mem_desc, row_set_mem_owner, executor);
  if (query_mem_desc.entry_count) {
    auto storage = result_set->allocateStorage(serialized_rows.target_init_vals);
    auto storage_buff = storage->getUnderlyingBuffer();
    memcpy(storage_buff, serialized_rows.buffer.data(), serialized_rows.buffer.size());
    result_set->unserializeCountDistinctColumns(serialized_rows);
  }
  result_set->none_encoded_strings_valid_ = true;
  result_set->none_encoded_strings_.emplace_back(
      std::move(serialized_rows.none_encoded_strings));
  return result_set;
}

void ResultSet::unserializeCountDistinctColumns(const TSerializedRows& serialized_rows) {
  for (const auto& count_distinct_set : serialized_rows.count_distinct_sets) {
    CHECK(count_distinct_set.remote_ptr);
    switch (count_distinct_set.type) {
      case TCountDistinctImplType::Bitmap: {
        CHECK(!count_distinct_set.storage.bitmap.empty());
        const auto bitmap_byte_sz = count_distinct_set.storage.bitmap.size();
        auto count_distinct_buffer = static_cast<int8_t*>(checked_malloc(bitmap_byte_sz));
        memcpy(
            count_distinct_buffer, &count_distinct_set.storage.bitmap[0], bitmap_byte_sz);
        row_set_mem_owner_->addCountDistinctBuffer(
            count_distinct_buffer, bitmap_byte_sz, true);
        storage_->addCountDistinctSetPointerMapping(
            count_distinct_set.remote_ptr,
            reinterpret_cast<int64_t>(count_distinct_buffer));
        break;
      }
      case TCountDistinctImplType::StdSet: {
        auto count_distinct_sparse_set =
            new std::set<int64_t>(count_distinct_set.storage.sparse_set);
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
  // look through the resultset to check if there are actualy any distinct columns before
  // doing this
  for (size_t target_idx = 0; target_idx < storage_->targets_.size(); ++target_idx) {
    const auto& target_info = storage_->targets_[target_idx];
    if (is_distinct_target(target_info)) {
      fixupCountDistinctPointers();
      break;
    }
  }
}

void ResultSet::fixupCountDistinctPointers() {
  CHECK_EQ(size_t(0), query_mem_desc_.entry_count_small);
  if (query_mem_desc_.entry_count > 100000) {
    const size_t worker_count = cpu_threads();
    std::vector<std::future<void>> fixup_threads;
    for (size_t i = 0,
                start_entry = 0,
                stride = (query_mem_desc_.entry_count + worker_count - 1) / worker_count;
         i < worker_count && start_entry < query_mem_desc_.entry_count;
         ++i, start_entry += stride) {
      const auto end_entry = std::min(start_entry + stride, query_mem_desc_.entry_count);
      fixup_threads.push_back(std::async(std::launch::async,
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
    for (size_t i = 0; i < query_mem_desc_.entry_count; ++i) {
      getRowAt(i, false, false, true);
    }
  }
  decltype(storage_->count_distinct_sets_mapping_)().swap(
      storage_->count_distinct_sets_mapping_);
}
