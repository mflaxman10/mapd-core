#include "QueryRenderer/ThriftUtils.h"

#include "QueryRenderer/Data/Transforms/XformOp.h"
#include "QueryRenderer/Utils/AnyDataType.h"
#include "Shared/Compressor.h"

namespace QueryRenderer {

namespace {
std::shared_ptr<AnyDataType> convert_value_renderdatum_to_anydatatype(
    const TRenderDatum& data) {
  CHECK_EQ(data.cnt, -1);

  switch (data.type) {
    case TDatumType::SMALLINT:
    case TDatumType::INT: {
      return std::make_shared<AnyDataType>(
          QueryDataType::INT,
          *(reinterpret_cast<int*>(const_cast<char*>(data.value.data()))));
    }
    case TDatumType::BIGINT:
      return std::make_shared<AnyDataType>(
          QueryDataType::INT64,
          *(reinterpret_cast<int64_t*>(const_cast<char*>(data.value.data()))));
    case TDatumType::FLOAT:
      return std::make_shared<AnyDataType>(
          QueryDataType::FLOAT,
          *(reinterpret_cast<float*>(const_cast<char*>(data.value.data()))));
    case TDatumType::DOUBLE:
      return std::make_shared<AnyDataType>(
          QueryDataType::DOUBLE,
          *(reinterpret_cast<double*>(const_cast<char*>(data.value.data()))));
    default:
      CHECK(false) << "Converting TDatumType " << data.type
                   << " to an AnyDataType is not supported.";
  }

  return nullptr;
}

std::shared_ptr<AnyDataType> convert_vector_renderdatum_to_anydatatype(
    const TRenderDatum& data) {
  CHECK_GE(data.cnt, 0);
  const auto compressor = BloscCompressor::getCompressor();
  switch (data.type) {
    case TDatumType::SMALLINT:
    case TDatumType::INT: {
      std::vector<int> vals(data.cnt);
      const auto num_bytes = data.cnt * sizeof(int);
      compressor->decompressOrMemcpy(
          (uint8_t*)data.value.data(), data.value.size(), (uint8_t*)&vals[0], num_bytes);

      return std::make_shared<AnyDataType>(std::move(vals));
    }
    case TDatumType::BIGINT: {
      std::vector<int64_t> vals(data.cnt);
      const auto num_bytes = data.cnt * sizeof(int64_t);
      compressor->decompressOrMemcpy(
          (uint8_t*)data.value.data(), data.value.size(), (uint8_t*)&vals[0], num_bytes);

      return std::make_shared<AnyDataType>(std::move(vals));
    }
    case TDatumType::FLOAT: {
      std::vector<float> vals(data.cnt);
      const auto num_bytes = data.cnt * sizeof(float);
      compressor->decompressOrMemcpy(
          (uint8_t*)data.value.data(), data.value.size(), (uint8_t*)&vals[0], num_bytes);

      return std::make_shared<AnyDataType>(std::move(vals));
    }
    case TDatumType::DOUBLE: {
      std::vector<double> vals(data.cnt);
      const auto num_bytes = data.cnt * sizeof(double);
      compressor->decompressOrMemcpy(
          (uint8_t*)data.value.data(), data.value.size(), (uint8_t*)&vals[0], num_bytes);

      return std::make_shared<AnyDataType>(std::move(vals));
    }
    default:
      CHECK(false) << "Converting TDatumType " << data.type
                   << " to an AnyDataType is not supported.";
  }

  return nullptr;
}

TRenderDatum convert_value_anydatatype_to_thrift(
    const std::shared_ptr<AnyDataType>& value,
    size_t* total_size) {
  CHECK(value);
  CHECK(!value->isVector());
  TRenderDatum rtn;
  rtn.cnt = -1;  // NOTE: -1 is a special value to indicate a singular value. Any cnt >= 0
                 // will indicate an array
  switch (value->getType()) {
    case QueryDataType::INT: {
      rtn.type = TDatumType::INT;
      auto val = value->getVal<int>();
      rtn.value = std::string(reinterpret_cast<char*>(&val), sizeof(int));
      break;
    }
    case QueryDataType::INT64: {
      rtn.type = TDatumType::BIGINT;
      auto val = value->getVal<int64_t>();
      rtn.value = std::string(reinterpret_cast<char*>(&val), sizeof(int64_t));
      break;
    }
    case QueryDataType::UINT: {
      rtn.type = TDatumType::INT;
      auto val = value->getVal<int>();
      rtn.value = std::string(reinterpret_cast<char*>(&val), sizeof(int));
      break;
    }
    case QueryDataType::UINT64: {
      rtn.type = TDatumType::BIGINT;
      auto val = value->getVal<int64_t>();
      rtn.value = std::string(reinterpret_cast<char*>(&val), sizeof(int64_t));
      break;
    }
    case QueryDataType::FLOAT: {
      rtn.type = TDatumType::FLOAT;
      auto val = value->getVal<float>();
      rtn.value = std::string(reinterpret_cast<char*>(&val), sizeof(float));
      break;
    }
    case QueryDataType::DOUBLE: {
      rtn.type = TDatumType::DOUBLE;
      auto val = value->getVal<double>();
      rtn.value = std::string(reinterpret_cast<char*>(&val), sizeof(double));
      break;
    }
    default:
      throw std::runtime_error("Converting render type " + to_string(value->getType()) +
                               " to thrift is not supported.");
  }

  if (total_size) {
    *total_size += rtn.value.size();
  }

  return rtn;
}

TRenderDatum convert_vector_anydatatype_to_thrift(
    const std::shared_ptr<AnyDataType>& value,
    size_t* total_size) {
  std::vector<uint8_t> compressed_data;

  // NOTE: as of 03/14/18 blosc returns an int for blosc_compress, meaning that it has a
  // max 2GB compressed size. Seems it could has limits then. Hopefully we never hit those
  // limits here.
  int new_size;

  CHECK(value);
  CHECK(value->isVector());
  TRenderDatum rtn;
  rtn.cnt = value->size();
  size_t type_size;
  const void* data_bytes = nullptr;

  // NOTE: the above void* data_bytes is being set to the data of a vector ref.
  // At this point, there is no multithreading, so the underlying data in that vector
  // will not change, but if multithreading could ever be supported by the time we
  // hit this code, this could break because the data could change underneath us.
  // TODO(croot): add data locks to prevent data change in a multi-thread env?
  switch (value->getType()) {
    case QueryDataType::INT: {
      rtn.type = TDatumType::INT;
      auto& vals = value->getVectorRef<QueryDataTypeSelector<QueryDataType::INT>::type>();
      data_bytes = &vals[0];
      type_size = sizeof(QueryDataTypeSelector<QueryDataType::INT>::type);
      break;
    }
    case QueryDataType::INT64: {
      rtn.type = TDatumType::BIGINT;
      auto& vals =
          value->getVectorRef<QueryDataTypeSelector<QueryDataType::INT64>::type>();
      data_bytes = &vals[0];
      type_size = sizeof(QueryDataTypeSelector<QueryDataType::INT64>::type);
      break;
    }
    case QueryDataType::UINT: {
      rtn.type = TDatumType::INT;
      auto& vals =
          value->getVectorRef<QueryDataTypeSelector<QueryDataType::UINT>::type>();
      data_bytes = &vals[0];
      type_size = sizeof(QueryDataTypeSelector<QueryDataType::UINT>::type);
      break;
    }
    case QueryDataType::UINT64: {
      rtn.type = TDatumType::BIGINT;
      auto& vals =
          value->getVectorRef<QueryDataTypeSelector<QueryDataType::UINT64>::type>();
      data_bytes = &vals[0];
      type_size = sizeof(QueryDataTypeSelector<QueryDataType::UINT64>::type);
      break;
    }
    case QueryDataType::FLOAT: {
      rtn.type = TDatumType::FLOAT;
      auto& vals =
          value->getVectorRef<QueryDataTypeSelector<QueryDataType::FLOAT>::type>();
      data_bytes = &vals[0];
      type_size = sizeof(QueryDataTypeSelector<QueryDataType::FLOAT>::type);
      break;
    }
    case QueryDataType::DOUBLE: {
      rtn.type = TDatumType::DOUBLE;
      auto& vals =
          value->getVectorRef<QueryDataTypeSelector<QueryDataType::DOUBLE>::type>();
      data_bytes = &vals[0];
      type_size = sizeof(QueryDataTypeSelector<QueryDataType::DOUBLE>::type);
      break;
    }
    default:
      throw std::runtime_error("Converting vector render type " +
                               to_string(value->getType()) +
                               " to thrift is not supported.");
  }

  auto num_bytes = value->size() * type_size;
  compressed_data.resize(num_bytes);
  const auto compressor = BloscCompressor::getCompressor();

  try {
    new_size = compressor->compress(
        (uint8_t*)data_bytes, num_bytes, (uint8_t*)&compressed_data[0], num_bytes, 0);
    rtn.value = std::string(reinterpret_cast<char*>(&compressed_data[0]), new_size);
  } catch (const CompressionFailedError& e) {
    rtn.value = std::string(reinterpret_cast<const char*>(data_bytes), num_bytes);
  }

  if (total_size) {
    (*total_size) += rtn.value.size();
  }
  return rtn;
}

TRenderDatum convert_anydatatype_to_thrift(const std::shared_ptr<AnyDataType>& value,
                                           size_t* total_size) {
  CHECK(value);
  if (value->isVector()) {
    return convert_vector_anydatatype_to_thrift(value, total_size);
  }
  return convert_value_anydatatype_to_thrift(value, total_size);
}

std::vector<TRenderDatum> convert_anydatatype_array_to_thrift(
    const AggDataList& anydatatype_array,
    size_t* total_size) {
  std::vector<TRenderDatum> rtn(anydatatype_array.size());
  for (size_t i = 0; i < anydatatype_array.size(); ++i) {
    rtn[i] = convert_anydatatype_to_thrift(anydatatype_array[i], total_size);
  }
  return rtn;
}
}  // namespace

AggDataList convert_renderdatum_array_to_anydatatype_array(
    const std::vector<TRenderDatum>& renderdatum_array) {
  AggDataList rtn(renderdatum_array.size());
  for (size_t i = 0; i < renderdatum_array.size(); ++i) {
    CHECK_GE(renderdatum_array[i].cnt, -1);
    if (renderdatum_array[i].cnt < 0) {
      rtn[i] = convert_value_renderdatum_to_anydatatype(renderdatum_array[i]);
    } else {
      rtn[i] = convert_vector_renderdatum_to_anydatatype(renderdatum_array[i]);
    }
  }
  return rtn;
}

std::vector<TRenderDatum> convert_anydatatype_array_to_renderdatum_array(
    const AggDataList& anydatatype_array) {
  std::vector<TRenderDatum> rtn(anydatatype_array.size());
  for (size_t i = 0; i < anydatatype_array.size(); ++i) {
    CHECK(anydatatype_array[i]);
    if (!anydatatype_array[i]->isVector()) {
      rtn[i] = convert_value_anydatatype_to_thrift(anydatatype_array[i], nullptr);
    } else {
      rtn[i] = convert_vector_anydatatype_to_thrift(anydatatype_array[i], nullptr);
    }
  }
  return rtn;
}

AggDataMap convertThriftAggDataMap(const TRenderAggDataMap& merged_data) {
  AggDataMap merged_agg_data;
  for (auto& eval_item : merged_data) {
    for (auto& table_item : eval_item.second) {
      for (auto& attr_item : table_item.second) {
        for (auto& op_item : attr_item.second) {
          merged_agg_data[eval_item.first][table_item.first][attr_item.first]
                         [op_item.first] = convert_renderdatum_array_to_anydatatype_array(
                             op_item.second);
        }
      }
    }
  }
  return merged_agg_data;
}

size_t convertAggDataMapForThrift(TRenderAggDataMap& thrift_merge_data,
                                  const AggDataMap& merge_data) {
  size_t data_sz(0);
  for (auto& eval_item : merge_data) {
    for (auto& table_item : eval_item.second) {
      for (auto& attr_item : table_item.second) {
        for (auto& op_item : attr_item.second) {
          thrift_merge_data[eval_item.first][table_item.first][attr_item.first]
                           [op_item.first] = convert_anydatatype_array_to_thrift(
                               op_item.second, &data_sz);
        }
      }
    }
  }
  return data_sz;
}

TRenderAggDataMap mergeDistributedRenderStepResults(
    const std::vector<TRenderStepResult>& leaf_render_steps_data) {
  CHECK(!leaf_render_steps_data.empty());

  TRenderAggDataMap merged_data;

  if (leaf_render_steps_data.size() > 1) {
    // TODO(croot): multi-thread this?
    for (auto& eval_item : leaf_render_steps_data[0].merge_data) {
      for (auto& table_item : eval_item.second) {
        for (auto& attr_item : table_item.second) {
          for (auto& op_item : attr_item.second) {
            merged_data[eval_item.first][table_item.first][attr_item.first]
                       [op_item.first] =
                           XformOp::mergeDistributedRenderStepOp(eval_item.first,
                                                                 table_item.first,
                                                                 attr_item.first,
                                                                 op_item.first,
                                                                 leaf_render_steps_data);
          }
        }
      }
    }
  } else {
    // make a copy of the first item of stepped results to start merging into
    merged_data = leaf_render_steps_data[0].merge_data;
  }

  return merged_data;
}

}  // namespace QueryRenderer
