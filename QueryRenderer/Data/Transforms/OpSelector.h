#ifndef QUERYRENDERER_DATA_TRANSFORM_OPEVALUATORSELECTOR_H_
#define QUERYRENDERER_DATA_TRANSFORM_OPEVALUATORSELECTOR_H_

#include "Enums.h"
#include "AggXformOp.h"
#include "FormulaXformOp.h"

namespace QueryRenderer {

template <OpType opType>
struct OpSelector {
  using type = void;
};

template <>
struct OpSelector<OpType::COUNT> {
  using type = AggCountOp;
};

template <>
struct OpSelector<OpType::COUNT_VALID> {
  using type = AggValidOp;
};

template <>
struct OpSelector<OpType::COUNT_MISSING> {
  using type = AggMissingOp;
};

template <>
struct OpSelector<OpType::MIN> {
  using type = AggMinOp;
};

template <>
struct OpSelector<OpType::MAX> {
  using type = AggMaxOp;
};

template <>
struct OpSelector<OpType::SUM> {
  using type = AggSumOp;
};

template <>
struct OpSelector<OpType::AVG> {
  using type = AggAvgOp;
};

template <>
struct OpSelector<OpType::VARIANCE> {
  using type = AggVarianceOp;
};

template <>
struct OpSelector<OpType::VARIANCEP> {
  using type = AggVariancePOp;
};

template <>
struct OpSelector<OpType::STDDEV> {
  using type = AggStdDevOp;
};

template <>
struct OpSelector<OpType::STDDEVP> {
  using type = AggStdDevPOp;
};

template <>
struct OpSelector<OpType::FORMULA> {
  using type = FormulaXformOp;
};

template <>
struct OpSelector<OpType::DISTINCT> {
  using type = AggDistinctOp;
};

template <>
struct OpSelector<OpType::COUNTDISTINCT> {
  using type = AggCountDistinctOp;
};

template <>
struct OpSelector<OpType::MEDIAN> {
  using type = AggMedianOp;
};

template <>
struct OpSelector<OpType::SQDIFFSUM> {
  using type = AggSqDiffSumOp;
};

template <>
struct OpSelector<OpType::DISTINCT_HISTOGRAM> {
  using type = AggDistinctHistogramOp;
};

template <>
struct OpSelector<OpType::TOPK> {
  using type = AggTopBottomKOp;
};

template <>
struct OpSelector<OpType::BOTTOMK> {
  using type = AggTopBottomKOp;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_DATA_TRANSFORM_OPEVALUATORSELECTOR_H_
