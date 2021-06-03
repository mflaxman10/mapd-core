#include "QueryRenderer/Data/Transforms/Aggregate/thrust/QueryDataThrustAggregator.h"

#include "QueryRenderer/Data/Transforms/Aggregate/thrust/Ops/Utils.h"
#include "QueryRenderer/Utils/thrust/ThrustBufferColumn.h"

namespace QueryRenderer {

/*********************** SUM evaluation ***********************/
namespace {
template <typename T, int NUM_ELEMS = 1>
struct SumEval {
  struct nullTransform {
    const T null_val;
    nullTransform(const T null_val) : null_val{null_val} {}
    __host__ __device__ T operator()(const T& v) const {
      if (v == null_val) {
        return T(0);
      }
      return v;
    }
  };
  struct keySum : public nullTransform {
    const int64_t invalid_key;

    keySum(const int64_t invalid_key, const T null_val)
        : nullTransform(null_val), invalid_key{invalid_key} {}

    __host__ __device__ T operator()(const ::thrust::tuple<T, int64_t>& val) const {
      if (::thrust::get<1>(val) == invalid_key) {
        return T(0);
      }
      return nullTransform::operator()(::thrust::get<0>(val));
    }
  };

  static AggDataList getReturnVal(const SQLTypeInfo& type_info, const T& val) {
    return {std::make_shared<AnyDataType>(
        TypeToQueryDataTypeSelector<T>::getQueryDataType(), val)};
  }

  static AggDataList eval(DataMgrThrustContext& execution_context,
                          const InteropBufferInfo& interop_buffer_info,
                          const LayoutAttrInfo& input_info,
                          const std::shared_ptr<ThrustBufferColumn<int64_t>>& key_col) {
    T val{0};
    auto col = createThrustBufferColumn<T, NUM_ELEMS>(
        interop_buffer_info.mapped_buffer_descriptor,
        input_info.attr_name,
        input_info.buffer_layout);
    auto const null_val = getNullValueFromTypeInfo<T>(input_info.type_info);

    // TODO(croot): handle overflow
    if (key_col) {
      auto zip_begin = ::thrust::make_zip_iterator(
          ::thrust::make_tuple(col->begin(), key_col->begin()));
      auto zip_end =
          ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), key_col->end()));
      val = ::thrust::transform_reduce(execution_context.device_policy,
                                       zip_begin,
                                       zip_end,
                                       keySum(interop_buffer_info.invalid_key, null_val),
                                       T(0),
                                       ::thrust::plus<T>());
    } else {
      val = ::thrust::transform_reduce(execution_context.device_policy,
                                       col->begin(),
                                       col->end(),
                                       nullTransform(null_val),
                                       T(0),
                                       ::thrust::plus<T>());
    }
    return getReturnVal(input_info.type_info, val);
  }
};

template <>
AggDataList SumEval<int64_t>::getReturnVal(const SQLTypeInfo& type_info,
                                           const int64_t& val) {
  if (type_info.is_decimal()) {
    detail::DecimalConverter conv(type_info.get_scale());
    return {std::make_shared<AnyDataType>(QueryDataType::DOUBLE, conv(val))};
  }
  return {std::make_shared<AnyDataType>(
      TypeToQueryDataTypeSelector<int64_t>::getQueryDataType(), val)};
}
}  // namespace

void AggSumEvaluator::runOp(const InteropBufferInfo& interop_buffer_info,
                            const LayoutAttrInfo& input_info,
                            const QueryDataType column_data_type,
                            const std::shared_ptr<ThrustBufferColumn<int64_t>>& key_col) {
  ThrustOpEvaluator::runMultiTypeOp<SumEval>(
      column_data_type, interop_buffer_info, input_info, key_col);
}

}  // namespace QueryRenderer
