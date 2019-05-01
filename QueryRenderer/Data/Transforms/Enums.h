#ifndef QUERYRENDERER_DATA_TRANSFORMS_ENUMS_H_
#define QUERYRENDERER_DATA_TRANSFORMS_ENUMS_H_

#include <string>

namespace QueryRenderer {

enum class XformType {
  AGGREGATE = 0,
  FORMULA,
  MAX_XFORM_TYPE  // Always keep MAX_XFORM_TYPE as last item
};

enum class OpType {
  COUNT = 0,
  COUNT_VALID,
  COUNT_MISSING,
  MIN,
  MAX,
  SUM,
  AVG,
  AVERAGE = AVG,
  MEAN = AVG,
  VARIANCE,
  VARIANCEP,
  STDDEV,
  STDDEVP,
  FORMULA,
  DISTINCT,
  COUNTDISTINCT,
  MEDIAN,
  QUANTILE,
  NON_CLIENT_FACING_SEPARATOR,  // All items prior to this are client facing (and can be
                                // referenced in vega), all items after are only operators
                                // available internally, and can't be referenced in vega
  SQDIFFSUM,
  DISTINCT_HISTOGRAM,  // TODO(croot): look for a way to generalize this into group-by,
                       // because ultimately a discrete histogram is a group-by with a
                       // count aggregate
  TOPK,     // Not exposing topk/bottomk yet. Ultimately they're group-by functions. So,
            // keeping
  BOTTOMK,  // them around for as they may have some properties useful for exposing
            // group-by in the future
  MAX_OP_TYPE  // Always keep an MAX_OP_TYPE as last item
};

std::string to_string(const XformType value);
int convertStringToXformTypeEnum(const std::string& val);
std::string getXformTypesAsStr();

std::string to_string(const OpType value);
int convertStringToOpTypeEnum(const std::string& val);

bool isAggOpType(const OpType opType);
bool isClientFacingOpType(const OpType opType);
std::string getAggOpsAsStr();

}  // namespace QueryRenderer

std::ostream& operator<<(std::ostream& os, const QueryRenderer::XformType value);
std::ostream& operator<<(std::ostream& os, const QueryRenderer::OpType value);

#endif  // QUERYRENDERER_DATA_TRANSFORMS_ENUMS_H_
