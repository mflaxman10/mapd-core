#include "ThriftUtils.h"
#include "Utils/AnyDataType.h"

namespace QueryRenderer {

namespace {
std::shared_ptr<AnyDataType> convert_value_renderdatum_to_anydatatype(const TRenderDatum& data) {
  CHECK(!data.is_array);

  switch (data.type) {
    case TDatumType::SMALLINT:
    case TDatumType::INT:
      return std::make_shared<AnyDataType>(QueryDataType::INT, (int)data.value.int_val);
    case TDatumType::BIGINT:
      return std::make_shared<AnyDataType>(QueryDataType::INT64, (int64_t)data.value.int_val);
    case TDatumType::FLOAT:
      return std::make_shared<AnyDataType>(QueryDataType::FLOAT, (float)data.value.real_val);
    case TDatumType::DOUBLE:
      return std::make_shared<AnyDataType>(QueryDataType::DOUBLE, (double)data.value.real_val);
    default:
      CHECK(false) << "Converting TDatumType " << data.type << " to an AnyDataType is not supported.";
  }

  return nullptr;
}

std::shared_ptr<AnyDataType> convert_vector_renderdatum_to_anydatatype(const TRenderDatum& data) {
  CHECK(data.is_array);

  switch (data.type) {
    case TDatumType::SMALLINT:
    case TDatumType::INT: {
      std::vector<int> vals;
      std::transform(
          data.value.arr_val.begin(), data.value.arr_val.end(), std::back_inserter(vals), [](const auto& datum) {
            CHECK(!datum.is_null);
            return (int)datum.val.int_val;
          });
      return std::make_shared<AnyDataType>(std::move(vals));
    }
    case TDatumType::BIGINT: {
      std::vector<int64_t> vals;
      std::transform(
          data.value.arr_val.begin(), data.value.arr_val.end(), std::back_inserter(vals), [](const auto& datum) {
            CHECK(!datum.is_null);
            return (int64_t)datum.val.int_val;
          });
      return std::make_shared<AnyDataType>(std::move(vals));
    }
    case TDatumType::FLOAT: {
      std::vector<float> vals;
      std::transform(
          data.value.arr_val.begin(), data.value.arr_val.end(), std::back_inserter(vals), [](const auto& datum) {
            CHECK(!datum.is_null);
            return (float)datum.val.real_val;
          });
      return std::make_shared<AnyDataType>(std::move(vals));
    }
    case TDatumType::DOUBLE: {
      std::vector<double> vals;
      std::transform(
          data.value.arr_val.begin(), data.value.arr_val.end(), std::back_inserter(vals), [](const auto& datum) {
            CHECK(!datum.is_null);
            return (double)datum.val.real_val;
          });
      return std::make_shared<AnyDataType>(std::move(vals));
    }
    default:
      CHECK(false) << "Converting TDatumType " << data.type << " to an AnyDataType is not supported.";
  }

  return nullptr;
}

TRenderDatum convert_value_anydatatype_to_thrift(const std::shared_ptr<AnyDataType>& value) {
  CHECK(value);
  CHECK(!value->isVector());
  TRenderDatum rtn;
  rtn.is_array = false;
  switch (value->getType()) {
    case QueryDataType::INT:
      rtn.type = TDatumType::INT;
      rtn.value.int_val = value->getVal<int>();
      break;
    case QueryDataType::INT64:
      rtn.type = TDatumType::BIGINT;
      rtn.value.int_val = value->getVal<int64_t>();
      break;
    case QueryDataType::UINT:
      rtn.type = TDatumType::INT;
      rtn.value.int_val = value->getVal<int>();
      break;
    case QueryDataType::UINT64:
      rtn.type = TDatumType::BIGINT;
      rtn.value.int_val = value->getVal<int64_t>();
      break;
    case QueryDataType::FLOAT:
      rtn.type = TDatumType::FLOAT;
      rtn.value.real_val = value->getVal<float>();
      break;
    case QueryDataType::DOUBLE:
      rtn.type = TDatumType::DOUBLE;
      rtn.value.real_val = value->getVal<double>();
      break;
    default:
      throw std::runtime_error("Converting render type " + to_string(value->getType()) +
                               " to thrift is not supported.");
  }

  return rtn;
}

TRenderDatum convert_vector_anydatatype_to_thrift(const std::shared_ptr<AnyDataType>& value) {
  CHECK(value);
  CHECK(value->isVector());
  TRenderDatum rtn;
  rtn.is_array = true;
  rtn.value.arr_val = std::vector<TDatum>();
  switch (value->getType()) {
    case QueryDataType::INT: {
      rtn.type = TDatumType::INT;
      auto& vals = value->getVectorRef<int>();
      std::transform(vals.begin(), vals.end(), std::back_inserter(rtn.value.arr_val), [](const auto val) {
        TDatum data;
        data.val.int_val = val;
        return data;
      });
    } break;
    case QueryDataType::INT64: {
      rtn.type = TDatumType::BIGINT;
      auto& vals = value->getVectorRef<int64_t>();
      std::transform(vals.begin(), vals.end(), std::back_inserter(rtn.value.arr_val), [](const auto val) {
        TDatum data;
        data.val.int_val = val;
        return data;
      });
    } break;
    case QueryDataType::UINT: {
      rtn.type = TDatumType::INT;
      auto& vals = value->getVectorRef<int>();
      std::transform(vals.begin(), vals.end(), std::back_inserter(rtn.value.arr_val), [](const auto val) {
        TDatum data;
        data.val.int_val = val;
        return data;
      });
    } break;
    case QueryDataType::UINT64: {
      rtn.type = TDatumType::BIGINT;
      auto& vals = value->getVectorRef<int64_t>();
      std::transform(vals.begin(), vals.end(), std::back_inserter(rtn.value.arr_val), [](const auto val) {
        TDatum data;
        data.val.int_val = val;
        return data;
      });
    } break;
    case QueryDataType::FLOAT: {
      rtn.type = TDatumType::FLOAT;
      auto& vals = value->getVectorRef<float>();
      std::transform(vals.begin(), vals.end(), std::back_inserter(rtn.value.arr_val), [](const auto val) {
        TDatum data;
        data.val.real_val = val;
        return data;
      });
    } break;
    case QueryDataType::DOUBLE: {
      rtn.type = TDatumType::DOUBLE;
      auto& vals = value->getVectorRef<double>();
      std::transform(vals.begin(), vals.end(), std::back_inserter(rtn.value.arr_val), [](const auto val) {
        TDatum data;
        data.val.real_val = val;
        return data;
      });
    } break;
    default:
      throw std::runtime_error("Converting vector render type " + to_string(value->getType()) +
                               " to thrift is not supported.");
  }
  return rtn;
}

TRenderDatum convert_anydatatype_to_thrift(const std::shared_ptr<AnyDataType>& value) {
  CHECK(value);
  if (value->isVector()) {
    return convert_vector_anydatatype_to_thrift(value);
  }
  return convert_value_anydatatype_to_thrift(value);
}
}  // namespace

AggDataMap convertThriftAggDataMap(const TRenderDataAggMap& merged_data) {
  AggDataMap merged_agg_data;
  for (auto& evalitem : merged_data) {
    for (auto& tableitem : evalitem.second) {
      for (auto& attritem : tableitem.second) {
        for (auto& opitem : attritem.second) {
          if (!opitem.second.is_array) {
            merged_agg_data[evalitem.first][tableitem.first][attritem.first][opitem.first] =
                convert_value_renderdatum_to_anydatatype(opitem.second);
          } else {
            merged_agg_data[evalitem.first][tableitem.first][attritem.first][opitem.first] =
                convert_vector_renderdatum_to_anydatatype(opitem.second);
          }
        }
      }
    }
  }
  return merged_agg_data;
}

void convertAggDataMapForThrift(TRenderDataAggMap& thrift_merge_data, const AggDataMap& merge_data) {
  for (auto& eval_item : merge_data) {
    for (auto& table_item : eval_item.second) {
      for (auto& attr_item : table_item.second) {
        for (auto& op_item : attr_item.second) {
          thrift_merge_data[eval_item.first][table_item.first][attr_item.first][op_item.first] =
              convert_anydatatype_to_thrift(op_item.second);
        }
      }
    }
  }
}

}  // namespace QueryRenderer
