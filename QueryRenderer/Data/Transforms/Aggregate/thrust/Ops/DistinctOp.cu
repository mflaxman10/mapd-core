#include "QueryRenderer/Data/Transforms/Aggregate/thrust/DistinctOpEvaluator.h"

#ifdef HAVE_CUDA
#include <cuda.h>
#endif  // HAVE_CUDA

#include "QueryRenderer/Data/Transforms/Aggregate/thrust/Ops/Utils.h"
#include "QueryRenderer/Utils/thrust/ThrustAllocatorDeviceVector.h"
#include "QueryRenderer/Utils/thrust/ThrustBufferColumn.h"

namespace QueryRenderer {

/********************* DISTINCT evaluation *********************/
namespace {
template <typename T, int NUM_ELEMS = 1>
struct DistinctEval {
  static AggDataList getReturnVal(const SQLTypeInfo&,
                                  ::thrust::device_ptr<T> distinct_vec,
                                  const size_t num_results) {
#ifdef HAVE_CUDA
    std::vector<T> h_results(num_results);

    // NOTE: cuMemcpy is much faster than thrust copy routines such as
    // std::vector<T>(result_vec.begin(), new_ends.first)) This is likely because the
    // std::vector copy does an iteration through the iterators. A direct memcpy is
    // much, much faster.
    cuMemcpyDtoH(&h_results[0],
                 (CUdeviceptr)::thrust::raw_pointer_cast(distinct_vec),
                 num_results * sizeof(T));
#else
    // TODO(croot): improve
    std::vector<T> h_results(distinct_vec, distinct_vec + num_results);
#endif
    return {std::make_shared<AnyDataType>(std::move(h_results))};
  }

  static AggDataList eval(DataMgrThrustContext& execution_context,
                          const InteropBufferInfo& interop_buffer_info,
                          const LayoutAttrInfo& input_info,
                          const std::shared_ptr<ThrustBufferColumn<int64_t>>& key_col) {
    // NOTE; not using count as a dependency here because we need the individual counts
    // per gpu. If we grabbed the count as a dependency we'd get the total of all
    // the entire distributed set.
    uint32_t num_items = 0;
    if (key_col) {
      num_items = ::thrust::count_if(execution_context.device_policy,
                                     key_col->begin(),
                                     key_col->end(),
                                     detail::is_valid(interop_buffer_info.invalid_key));
    } else {
      num_items = interop_buffer_info.layout_buffer->getLayoutManager().numItems(
          input_info.buffer_layout);
    }

    if (!num_items) {
      return {std::make_shared<AnyDataType>(std::vector<T>())};
    }

    // TODO(croot): use data mgr to allocate these extra arrays
    auto distinct_vec = make_device_vector_from_context<T>(execution_context, num_items);
    auto col = createThrustBufferColumn<T, NUM_ELEMS>(
        interop_buffer_info.mapped_buffer_descriptor,
        input_info.attr_name,
        input_info.buffer_layout);
    if (key_col) {
      ::thrust::copy_if(execution_context.device_policy,
                        col->begin(),
                        col->end(),
                        key_col->begin(),
                        distinct_vec.begin(),
                        detail::is_valid(interop_buffer_info.invalid_key));
    } else {
      ::thrust::copy(execution_context.device_policy,
                     col->begin(),
                     col->end(),
                     distinct_vec.begin());
    }

    ::thrust::sort(
        execution_context.device_policy, distinct_vec.begin(), distinct_vec.end());
    auto new_end = ::thrust::unique(
        execution_context.device_policy, distinct_vec.begin(), distinct_vec.end());

    auto const num_results = new_end - distinct_vec.begin();
    return getReturnVal(input_info.type_info, distinct_vec.data(), num_results);
  }
};

template <>
AggDataList DistinctEval<int64_t>::getReturnVal(
    const SQLTypeInfo& type_info,
    ::thrust::device_ptr<int64_t> distinct_vec,
    const size_t num_results) {
#ifdef HAVE_CUDA
  std::vector<int64_t> h_results(num_results);
  // NOTE: cuMemcpy is much faster than thrust copy routines such as
  // std::vector<T>(result_vec.begin(), new_ends.first)) This is likely because the
  // std::vector copy does an iteration through the iterators. A direct memcpy is much,
  // much faster.
  cuMemcpyDtoH(&h_results[0],
               (CUdeviceptr)::thrust::raw_pointer_cast(distinct_vec),
               num_results * sizeof(int64_t));
#else
  std::vector<int64_t> h_results(distinct_vec, distinct_vec + num_results);
#endif  // HAVE_CUDA

  if (type_info.is_decimal()) {
    detail::DecimalConverter conv(type_info.get_scale());
    std::vector<double> conv_h_results(num_results);
    // TODO(croot): multi-thread this conversion or use thrust, or do one or the other
    // depending on available memory? Right now I'm making the assumption that the
    // cardinality of a decimal column will be small, in which case this conversion will
    // be quick.
    std::transform(h_results.begin(),
                   h_results.end(),
                   conv_h_results.begin(),
                   [&conv](const int64_t v) { return conv(v); });
    return {std::make_shared<AnyDataType>(std::move(conv_h_results))};
  }
  return {std::make_shared<AnyDataType>(std::move(h_results))};
}
}  // namespace

AggDataList DistinctOpEvaluator::runOp(
    DataMgrThrustContext& thrust_context,
    const InteropBufferInfo& interop_buffer_info,
    const LayoutAttrInfo& input_info,
    const QueryDataType column_data_type,
    const std::shared_ptr<ThrustBufferColumn<int64_t>>& key_col) {
  return ThrustOpEvaluator::runMultiTypeOp<DistinctEval>(
      thrust_context, column_data_type, interop_buffer_info, input_info, key_col);
}

}  // namespace QueryRenderer
