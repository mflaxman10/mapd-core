#include "ThriftUtils.h"
#include "Utils/AnyDataType.h"

namespace QueryRenderer {

namespace {
AnyDataType convert_renderdatum_to_anydatatype(const TRenderDatum& data) {
  CHECK(!data.is_array);

  switch (data.type) {
    case TDatumType::SMALLINT:
    case TDatumType::INT:
      return AnyDataType(QueryDataType::INT, (int)data.value.int_val);
    case TDatumType::BIGINT:
      return AnyDataType(QueryDataType::INT64, (int64_t)data.value.int_val);
    case TDatumType::FLOAT:
      return AnyDataType(QueryDataType::FLOAT, (float)data.value.real_val);
    case TDatumType::DOUBLE:
      return AnyDataType(QueryDataType::DOUBLE, (double)data.value.real_val);
    default:
      CHECK(false) << "Converting TDatumType " << data.type << " to an AnyDataType is not supported.";
  }

  return AnyDataType();
}

TRenderDatum convert_anydatatype_to_thrift(const AnyDataType& value) {
  TRenderDatum rtn;
  rtn.is_array = false;
  switch (value.getType()) {
    case QueryDataType::INT:
      rtn.type = TDatumType::INT;
      rtn.value.int_val = value.getVal<int>();
      break;
    case QueryDataType::INT64:
      rtn.type = TDatumType::BIGINT;
      rtn.value.int_val = value.getVal<int64_t>();
      break;
    case QueryDataType::UINT:
      rtn.type = TDatumType::INT;
      rtn.value.int_val = value.getVal<int>();
      break;
    case QueryDataType::UINT64:
      rtn.type = TDatumType::BIGINT;
      rtn.value.int_val = value.getVal<int64_t>();
      break;
    case QueryDataType::FLOAT:
      rtn.type = TDatumType::FLOAT;
      rtn.value.real_val = value.getVal<float>();
      break;
    case QueryDataType::DOUBLE:
      rtn.type = TDatumType::DOUBLE;
      rtn.value.real_val = value.getVal<double>();
      break;
    default:
      throw std::runtime_error("Converting render type " + to_string(value.getType()) + " to thrift is not supported.");
  }
  return rtn;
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
                convert_renderdatum_to_anydatatype(opitem.second);
          } else {
            CHECK(false);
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
