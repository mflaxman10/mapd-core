#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ValidOpEvaluator.h"

#include "QueryRenderer/Utils/thrust/ThrustBufferColumn.h"

namespace QueryRenderer {

/*********************** VALID evaluation ***********************/
namespace {

template <typename T, int NUM_ELEMS = 1>
struct ValidEval {
  struct is_key_notnull {
    const int64_t invalid_key;
    const T null_val;

    is_key_notnull(const int64_t invalid_key, const T null_val)
        : invalid_key{invalid_key}, null_val{null_val} {}

    __host__ __device__ bool operator()(const ::thrust::tuple<T, int64_t>& val) const {
      return ::thrust::get<1>(val) != invalid_key && ::thrust::get<0>(val) != null_val;
    }
  };

  struct is_not_null {
    const T null_val;

    is_not_null(T null_val) : null_val{null_val} {}

    __host__ __device__ bool operator()(const T& val) { return val != null_val; }
  };

  static AggDataList eval(DataMgrThrustContext& execution_context,
                          const InteropBufferInfo& interop_buffer_info,
                          const LayoutAttrInfo& input_info,
                          const std::shared_ptr<ThrustBufferColumn<int64_t>>& key_col) {
    uint32_t val{0};
    auto col = createThrustBufferColumn<T, NUM_ELEMS>(
        interop_buffer_info.mapped_buffer_descriptor,
        input_info.attr_name,
        input_info.buffer_layout);
    auto const null_val = getNullValueFromTypeInfo<T>(input_info.type_info);
    if (key_col) {
      auto zip_begin = ::thrust::make_zip_iterator(
          ::thrust::make_tuple(col->begin(), key_col->begin()));
      auto zip_end =
          ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), key_col->end()));
      val = ::thrust::count_if(execution_context.device_policy,
                               zip_begin,
                               zip_end,
                               is_key_notnull(interop_buffer_info.invalid_key, null_val));
    } else {
      val = ::thrust::count_if(execution_context.device_policy,
                               col->begin(),
                               col->end(),
                               is_not_null(null_val));
    }
    return {std::make_shared<AnyDataType>(QueryDataType::UINT, val)};
  }
};

}  // namespace

AggDataList ValidOpEvaluator::runOp(
    DataMgrThrustContext& thrust_context,
    const InteropBufferInfo& interop_buffer_info,
    const LayoutAttrInfo& input_info,
    const QueryDataType column_data_type,
    const std::shared_ptr<ThrustBufferColumn<int64_t>>& key_col) {
  return ThrustOpEvaluator::runMultiTypeOp<ValidEval>(
      thrust_context, column_data_type, interop_buffer_info, input_info, key_col);
}

}  // namespace QueryRenderer
