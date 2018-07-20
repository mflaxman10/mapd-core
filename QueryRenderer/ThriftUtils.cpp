#include "ThriftUtils.h"
#include "Data/Transforms/Types.h"
#include "Utils/AnyDataType.h"

#ifdef HAVE_BLOSC
#include <Shared/thread_count.h>
#include <blosc.h>
#endif

namespace QueryRenderer {

namespace {
std::shared_ptr<AnyDataType> convert_value_renderdatum_to_anydatatype(
    const TRenderDatum& data) {
  CHECK_EQ(data.cnt, 0);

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
  CHECK_GE(data.cnt, 1);

#ifdef HAVE_BLOSC
  // TODO(croot): what's a good configuration for number of threads to use for the
  // compressor? Perhaps just use the env settings to make it configurable in the env:
  // see: https://github.com/Blosc/c-blosc/blob/master/blosc/blosc.h#L172
  blosc_set_nthreads((cpu_threads() / 2) + 1);
#endif  // HAVE_BLOSC

  switch (data.type) {
    case TDatumType::SMALLINT:
    case TDatumType::INT: {
      std::vector<int> vals(data.cnt);
      const auto bytesz = data.cnt * sizeof(int);
#ifdef HAVE_BLOSC
      if (data.value.size() < bytesz) {
        blosc_decompress(data.value.data(), &vals[0], bytesz);
      } else {
        std::memcpy(&vals[0], data.value.data(), bytesz);
      }
#else
      std::memcpy(&vals[0], data.value.data(), bytesz);
#endif
      return std::make_shared<AnyDataType>(std::move(vals));
    }
    case TDatumType::BIGINT: {
      std::vector<int64_t> vals(data.cnt);
      const auto bytesz = data.cnt * sizeof(int64_t);
#ifdef HAVE_BLOSC
      if (data.value.size() < bytesz) {
        blosc_decompress(data.value.data(), &vals[0], bytesz);
      } else {
        std::memcpy(&vals[0], data.value.data(), bytesz);
      }
#else
      std::memcpy(&vals[0], data.value.data(), bytesz);
#endif
      return std::make_shared<AnyDataType>(std::move(vals));
    }
    case TDatumType::FLOAT: {
      std::vector<float> vals(data.cnt);
      const auto bytesz = data.cnt * sizeof(float);
#ifdef HAVE_BLOSC
      if (data.value.size() < bytesz) {
        blosc_decompress(data.value.data(), &vals[0], bytesz);
      } else {
        std::memcpy(&vals[0], data.value.data(), bytesz);
      }
#else
      std::memcpy(&vals[0], data.value.data(), bytesz);
#endif
      return std::make_shared<AnyDataType>(std::move(vals));
    }
    case TDatumType::DOUBLE: {
      std::vector<double> vals(data.cnt);
      const auto bytesz = data.cnt * sizeof(double);
#ifdef HAVE_BLOSC
      if (data.value.size() < bytesz) {
        blosc_decompress(data.value.data(), &vals[0], bytesz);
      } else {
        std::memcpy(&vals[0], data.value.data(), bytesz);
      }
#else
      std::memcpy(&vals[0], data.value.data(), bytesz);
#endif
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
    size_t* total_sz) {
  CHECK(value);
  CHECK(!value->isVector());
  TRenderDatum rtn;
  rtn.cnt = 0;  // NOTE: 0 is a special value to indicate a singular value. Any cnt > 0
                // will indicate an array
  switch (value->getType()) {
    case QueryDataType::INT: {
      rtn.type = TDatumType::INT;
      auto val = value->getVal<int>();
      rtn.value = std::string(reinterpret_cast<char*>(&val), sizeof(int));
    } break;
    case QueryDataType::INT64: {
      rtn.type = TDatumType::BIGINT;
      auto val = value->getVal<int64_t>();
      rtn.value = std::string(reinterpret_cast<char*>(&val), sizeof(int64_t));
    } break;
    case QueryDataType::UINT: {
      rtn.type = TDatumType::INT;
      auto val = value->getVal<int>();
      rtn.value = std::string(reinterpret_cast<char*>(&val), sizeof(int));
    } break;
    case QueryDataType::UINT64: {
      rtn.type = TDatumType::BIGINT;
      auto val = value->getVal<int64_t>();
      rtn.value = std::string(reinterpret_cast<char*>(&val), sizeof(int64_t));
    } break;
    case QueryDataType::FLOAT: {
      rtn.type = TDatumType::FLOAT;
      auto val = value->getVal<float>();
      rtn.value = std::string(reinterpret_cast<char*>(&val), sizeof(float));
    } break;
    case QueryDataType::DOUBLE: {
      rtn.type = TDatumType::DOUBLE;
      auto val = value->getVal<double>();
      rtn.value = std::string(reinterpret_cast<char*>(&val), sizeof(double));
    } break;
    default:
      throw std::runtime_error("Converting render type " + to_string(value->getType()) +
                               " to thrift is not supported.");
  }

  if (total_sz) {
    *total_sz += rtn.value.size();
  }

  return rtn;
}

TRenderDatum convert_vector_anydatatype_to_thrift(
    const std::shared_ptr<AnyDataType>& value,
    size_t* total_sz) {
#ifdef HAVE_BLOSC
  // TODO(croot): what's a good configuration for number of threads to use for the
  // compressor? Perhaps just use the env settings to make it configurable in the env:
  // see: https://github.com/Blosc/c-blosc/blob/master/blosc/blosc.h#L172
  blosc_set_nthreads((cpu_threads() / 2) + 1);

  // TODO(croot): also, do we want to make the compressor configurable, maybe via the env?
  // See above link
  auto rcode = blosc_set_compressor(BLOSC_ZSTD_COMPNAME);
  RUNTIME_EX_ASSERT(
      rcode >= 0,
      "Cannot compress render data using " + std::string(BLOSC_ZSTD_COMPNAME));
  std::vector<uint8_t> compressed_data;

  // NOTE: as of 03/14/18 blosc returns an int for blosc_compress, meaning that it has a
  // max 2GB compressed size. Seems it could has limits then. Hopefully we never hit those
  // limits here.
  int newsz;
#endif  // HAVE_BLOSC

  CHECK(value);
  CHECK(value->isVector());
  TRenderDatum rtn;
  rtn.cnt = value->size();
  size_t typesz;
  const void* dataptr = nullptr;

  // NOTE: the above void* dataptr is being set to the data of a vector ref.
  // At this point, there is no multithreading, so the underlying data in that vector
  // will not change, but if multithreading could ever be supported by the time we
  // hit this code, this could break because the data could change underneath us.
  // TODO(croot): add data locks to prevent data change in a multi-thread env?
  switch (value->getType()) {
    case QueryDataType::INT: {
      rtn.type = TDatumType::INT;
      auto& vals = value->getVectorRef<QueryDataTypeSelector<QueryDataType::INT>::type>();
      dataptr = &vals[0];
      typesz = sizeof(QueryDataTypeSelector<QueryDataType::INT>::type);
    } break;
    case QueryDataType::INT64: {
      rtn.type = TDatumType::BIGINT;
      auto& vals =
          value->getVectorRef<QueryDataTypeSelector<QueryDataType::INT64>::type>();
      dataptr = &vals[0];
      typesz = sizeof(QueryDataTypeSelector<QueryDataType::INT64>::type);
    } break;
    case QueryDataType::UINT: {
      rtn.type = TDatumType::INT;
      auto& vals =
          value->getVectorRef<QueryDataTypeSelector<QueryDataType::UINT>::type>();
      dataptr = &vals[0];
      typesz = sizeof(QueryDataTypeSelector<QueryDataType::UINT>::type);
    } break;
    case QueryDataType::UINT64: {
      rtn.type = TDatumType::BIGINT;
      auto& vals =
          value->getVectorRef<QueryDataTypeSelector<QueryDataType::UINT64>::type>();
      dataptr = &vals[0];
      typesz = sizeof(QueryDataTypeSelector<QueryDataType::UINT64>::type);
    } break;
    case QueryDataType::FLOAT: {
      rtn.type = TDatumType::FLOAT;
      auto& vals =
          value->getVectorRef<QueryDataTypeSelector<QueryDataType::FLOAT>::type>();
      dataptr = &vals[0];
      typesz = sizeof(QueryDataTypeSelector<QueryDataType::FLOAT>::type);
    } break;
    case QueryDataType::DOUBLE: {
      rtn.type = TDatumType::DOUBLE;
      auto& vals =
          value->getVectorRef<QueryDataTypeSelector<QueryDataType::DOUBLE>::type>();
      dataptr = &vals[0];
      typesz = sizeof(QueryDataTypeSelector<QueryDataType::DOUBLE>::type);
    } break;
    default:
      throw std::runtime_error("Converting vector render type " +
                               to_string(value->getType()) +
                               " to thrift is not supported.");
  }

  size_t bytesz = value->size() * typesz;
#ifdef HAVE_BLOSC
  compressed_data.resize(bytesz);
  // TODO(croot): expose an option for the compression level, or use a env-defined
  // variable: see: https://github.com/Blosc/c-blosc/blob/master/blosc/blosc.h#L179
  newsz = blosc_compress(5, 1, typesz, bytesz, dataptr, &compressed_data[0], bytesz);

  RUNTIME_EX_ASSERT(newsz >= 0,
                    "Error compressing vector anydatatype of type " +
                        to_string(value->getType()) +
                        " to thrift with blosc. Error code: " + std::to_string(newsz));
  if (newsz) {
    rtn.value = std::string(reinterpret_cast<char*>(&compressed_data[0]), newsz);
  } else {
    rtn.value = std::string(reinterpret_cast<const char*>(dataptr), bytesz);
  }
#else
  rtn.value = std::string(reinterpret_cast<const char*>(dataptr), bytesz);
#endif  // HAVE_BLOSC

  if (total_sz) {
    (*total_sz) += rtn.value.size();
  }
  return rtn;
}

TRenderDatum convert_anydatatype_to_thrift(const std::shared_ptr<AnyDataType>& value,
                                           size_t* total_sz) {
  CHECK(value);
  if (value->isVector()) {
    return convert_vector_anydatatype_to_thrift(value, total_sz);
  }
  return convert_value_anydatatype_to_thrift(value, total_sz);
}

std::vector<TRenderDatum> convert_anydatatype_array_to_thrift(
    const AggDataList& anydatatype_array,
    size_t* total_sz) {
  std::vector<TRenderDatum> rtn(anydatatype_array.size());
  for (size_t i = 0; i < anydatatype_array.size(); ++i) {
    rtn[i] = convert_anydatatype_to_thrift(anydatatype_array[i], total_sz);
  }
  return rtn;
}
}  // namespace

AggDataList convert_renderdatum_array_to_anydatatype_array(
    const std::vector<TRenderDatum>& renderdatum_array) {
  AggDataList rtn(renderdatum_array.size());
  for (size_t i = 0; i < renderdatum_array.size(); ++i) {
    CHECK_GE(renderdatum_array[i].cnt, 0);
    if (renderdatum_array[i].cnt == 0) {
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
  for (auto& evalitem : merged_data) {
    for (auto& tableitem : evalitem.second) {
      for (auto& attritem : tableitem.second) {
        for (auto& opitem : attritem.second) {
          merged_agg_data[evalitem.first][tableitem.first][attritem.first][opitem.first] =
              convert_renderdatum_array_to_anydatatype_array(opitem.second);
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

std::unique_ptr<TRenderAggDataMap> mergeDistributedRenderStepResults(
    const std::vector<TRenderStepResult>& leaf_render_steps_data) {
  CHECK(!leaf_render_steps_data.empty());

  std::unique_ptr<TRenderAggDataMap> merged_data;

  if (leaf_render_steps_data.size() > 1) {
    merged_data.reset(new TRenderAggDataMap());

    // TODO(croot): multi-thread this?
    for (auto& eval_item : leaf_render_steps_data[0].merge_data) {
      for (auto& table_item : eval_item.second) {
        for (auto& attr_item : table_item.second) {
          for (auto& op_item : attr_item.second) {
            (*merged_data)[eval_item.first][table_item.first][attr_item.first]
                          [op_item.first] = OpEvaluator::mergeDistributedRenderStepOp(
                              eval_item.first,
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
    merged_data.reset(new TRenderAggDataMap(leaf_render_steps_data[0].merge_data));
  }

  return merged_data;
}

}  // namespace QueryRenderer
