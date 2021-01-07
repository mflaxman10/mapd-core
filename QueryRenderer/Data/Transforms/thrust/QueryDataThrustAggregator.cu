#include "QueryRenderer/Data/Transforms/thrust/QueryDataThrustAggregator.h"

#ifdef HAVE_CUDA
#include <cuda.h>
#endif  // HAVE_CUDA
#include <thrust/binary_search.h>
#include <thrust/extrema.h>
#include <thrust/gather.h>
#include <thrust/inner_product.h>
#include <thrust/iterator/constant_iterator.h>
#include <thrust/reduce.h>
#include <thrust/sequence.h>
#include <thrust/system_error.h>
#include <thrust/unique.h>

#include "GfxDriver/RenderError.h"
#include "QueryRenderer/Utils/NumericUtils.h"
#include "QueryRenderer/Utils/thrust/ThrustAllocatorDeviceVector.h"
#include "QueryRenderer/Utils/thrust/ThrustBufferColumn.h"

namespace QueryRenderer {

#ifndef HAVE_CUDA
using std::min;
#endif

void ThrustOpEvaluator::runOp(std::shared_ptr<ThrustOpEvaluator>& op_evaluator,
                              InteropBufferInfo interop_buffer_info,
                              const LayoutAttrInfo& input_info) {
  CHECK(op_evaluator);
  auto const dataType = LayoutAttrInfo::getTypeFromLayoutAttr(input_info);

  auto* layout_buffer = interop_buffer_info.layout_buffer;
  auto offset =
      layout_buffer->getLayoutManager().getOffsetBytes(input_info.buffer_layout);
  interop_buffer_info.mapped_buffer_descriptor.handle += offset;
  interop_buffer_info.mapped_buffer_descriptor.num_bytes =
      layout_buffer->getLayoutManager().getNumUsedBytes(input_info.buffer_layout);

  std::shared_ptr<ThrustBufferColumn<int64_t>> key_col;
  if (input_info.buffer_layout->hasAttribute("key") &&
      input_info.buffer_layout->getAttributeType("key") == gfx::BufferAttrType::kInt64) {
    key_col = createThrustBufferColumn<int64_t>(
        interop_buffer_info.mapped_buffer_descriptor, "key", input_info.buffer_layout);
  }

  try {
    op_evaluator->runOp(interop_buffer_info, input_info, dataType, key_col);
  } catch (std::bad_alloc& err) {
    throw gfx::OutOfGpuMemoryError(err.what());
  } catch (::thrust::system_error& err) {
    throw std::runtime_error(err.what());
  }
}

namespace {

struct is_valid {
  const int64_t invalid_key;
  is_valid(const int64_t invalid_key) : invalid_key{invalid_key} {}
  __host__ __device__ bool operator()(const int64_t& val) { return val != invalid_key; }
};

}  // namespace

/*********************** COUNT evaluator ***********************/
template <>
void AggCountOpEvaluator<AggCountOp>::runOp(
    const InteropBufferInfo& interop_buffer_info,
    const LayoutAttrInfo& input_info,
    const QueryDataType column_data_type,
    const std::shared_ptr<ThrustBufferColumn<int64_t>>& key_col) {
  uint32_t val{0};
  if (key_col) {
    val = ::thrust::count_if(getExecutionContext().device_policy,
                             key_col->begin(),
                             key_col->end(),
                             is_valid(interop_buffer_info.invalid_key));
  } else {
    val = interop_buffer_info.layout_buffer->getLayoutManager().numItems(
        input_info.buffer_layout);
  }
  results_ = {std::make_shared<AnyDataType>(QueryDataType::UINT, val)};
}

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

template <>
void AggCountOpEvaluator<AggValidOp>::runOp(
    const InteropBufferInfo& interop_buffer_info,
    const LayoutAttrInfo& input_info,
    const QueryDataType column_data_type,
    const std::shared_ptr<ThrustBufferColumn<int64_t>>& key_col) {
  ThrustOpEvaluator::runMultiTypeOp<ValidEval>(
      column_data_type, interop_buffer_info, input_info, key_col);
}

/********************** MISSING evaluation **********************/
namespace {

template <typename T, int NUM_ELEMS = 1>
struct MissingEval {
  struct is_key_null {
    const int64_t invalid_key;
    const T null_val;

    is_key_null(const int64_t invalid_key, const T null_val)
        : invalid_key{invalid_key}, null_val{null_val} {}

    __host__ __device__ bool operator()(const ::thrust::tuple<T, int64_t>& val) const {
      return ::thrust::get<1>(val) != invalid_key && ::thrust::get<0>(val) == null_val;
    }
  };

  struct is_null {
    const T null_val;

    is_null(T null_val) : null_val{null_val} {}

    __host__ __device__ bool operator()(const T& val) { return val == null_val; }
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
                               is_key_null(interop_buffer_info.invalid_key, null_val));
    } else {
      val = ::thrust::count_if(
          execution_context.device_policy, col->begin(), col->end(), is_null(null_val));
    }
    return {std::make_shared<AnyDataType>(QueryDataType::UINT, val)};
  }
};

}  // namespace

template <>
void AggCountOpEvaluator<AggMissingOp>::runOp(
    const InteropBufferInfo& interop_buffer_info,
    const LayoutAttrInfo& input_info,
    const QueryDataType column_data_type,
    const std::shared_ptr<ThrustBufferColumn<int64_t>>& key_col) {
  ThrustOpEvaluator::runMultiTypeOp<MissingEval>(
      column_data_type, interop_buffer_info, input_info, key_col);
}

/************************ MIN evaluation ************************/
namespace {

// taken from SqlTypesLayout.h exp_to_scale
// TODO(croot): Copying that function here as otherwise #include<SqlTypesLayout.h>
// gets a bunch of compilation warnings that need to be fixed.
// Once those are fixed, we can remove this.
inline double exp_to_scale(const unsigned exp) {
  double res{1.0};
  for (unsigned i = 0; i < exp; ++i) {
    res *= 10.0;
  }
  return res;
}

struct DecimalConverter {
  const double scale;
  DecimalConverter(const unsigned exponent) : scale{exp_to_scale(exponent)} {}
  __host__ __device__ double operator()(const int64_t& val) const {
    return static_cast<double>(val) / scale;
  }
};

template <typename T, int NUM_ELEMS = 1>
struct MinimumEval {
  struct nullCompare {
    const T null_val;
    nullCompare(const T null_val) : null_val{null_val} {}
    __host__ __device__ bool operator()(const T& v1, const T& v2) const {
      if (v2 == null_val) {
        return true;
      } else if (v1 == null_val) {
        return false;
      }
      return v1 < v2;
    }
  };

  struct tupleCompare : public nullCompare {
    const int64_t invalid_key;

    tupleCompare(const int64_t invalid_key, const T null_val)
        : nullCompare{null_val}, invalid_key{invalid_key} {}

    __host__ __device__ bool operator()(const ::thrust::tuple<T, int64_t>& a,
                                        const ::thrust::tuple<T, int64_t>& b) const {
      if (::thrust::get<1>(b) == invalid_key) {
        return true;
      } else if (::thrust::get<1>(a) == invalid_key) {
        return false;
      }
      return nullCompare::operator()(::thrust::get<0>(a), ::thrust::get<0>(b));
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

    if (key_col) {
      auto zip_begin = ::thrust::make_zip_iterator(
          ::thrust::make_tuple(col->begin(), key_col->begin()));
      auto zip_end =
          ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), key_col->end()));
      auto min_elem =
          ::thrust::min_element(execution_context.device_policy,
                                zip_begin,
                                zip_end,
                                tupleCompare(interop_buffer_info.invalid_key, null_val));
      if (min_elem == zip_end ||
          ::thrust::get<1>(*min_elem) == interop_buffer_info.invalid_key) {
        val = null_val;
      } else {
        val = ::thrust::get<0>(*min_elem);
      }
    } else {
      auto min_elem = ::thrust::min_element(execution_context.device_policy,
                                            col->begin(),
                                            col->end(),
                                            nullCompare(null_val));

      // the < 0 check below is to handle the special case where all values are null. The
      // thrust implementation of min_element here sets an initial value of
      // std::numerical_limits<T>::max() with an iterator offset of -1. See
      // <thrust/system/detail/generic/extrema.inl>::min_element
      // If all the elements are null, the nullCompare() check will always return true,
      // which means the dummy initial item created by thrust is considered the min, so
      // the -1 is returned as the iterator offset from col->begin().
      if (min_elem == col->end() || min_elem - col->begin() < 0) {
        val = null_val;
      } else {
        val = *min_elem;
      }
    }
    if (val == null_val) {
      val = getNullValue<T>();
    }
    return getReturnVal(input_info.type_info, val);
  }
};

template <>
AggDataList MinimumEval<int64_t>::getReturnVal(const SQLTypeInfo& type_info,
                                               const int64_t& val) {
  if (type_info.is_decimal()) {
    DecimalConverter conv(type_info.get_scale());
    return {std::make_shared<AnyDataType>(QueryDataType::DOUBLE, conv(val))};
  }
  return {std::make_shared<AnyDataType>(
      TypeToQueryDataTypeSelector<int64_t>::getQueryDataType(), val)};
}

}  // namespace

template <>
void AggMinMaxOpEvaluator<AggMinOp>::runOp(
    const InteropBufferInfo& interop_buffer_info,
    const LayoutAttrInfo& input_info,
    const QueryDataType column_data_type,
    const std::shared_ptr<ThrustBufferColumn<int64_t>>& key_col) {
  ThrustOpEvaluator::runMultiTypeOp<MinimumEval>(
      column_data_type, interop_buffer_info, input_info, key_col);
}

/************************ MAX evaluation ************************/
namespace {
template <typename T, int NUM_ELEMS = 1>
struct MaximumEval {
  struct nullCompare {
    const T null_val;
    nullCompare(const T null_val) : null_val{null_val} {}
    __host__ __device__ bool operator()(const T& v1, const T& v2) const {
      if (v2 == null_val) {
        return false;
      } else if (v1 == null_val) {
        return true;
      }
      return v1 < v2;
    }
  };

  struct tupleCompare : nullCompare {
    const int64_t invalid_key;

    tupleCompare(const int64_t invalid_key, const T null_val)
        : nullCompare{null_val}, invalid_key{invalid_key} {}

    __host__ __device__ bool operator()(const ::thrust::tuple<T, int64_t>& a,
                                        const ::thrust::tuple<T, int64_t>& b) const {
      if (::thrust::get<1>(b) == invalid_key) {
        return false;
      } else if (::thrust::get<1>(a) == invalid_key) {
        return true;
      }
      return nullCompare::operator()(::thrust::get<0>(a), ::thrust::get<0>(b));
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
    if (key_col) {
      auto zip_begin = ::thrust::make_zip_iterator(
          ::thrust::make_tuple(col->begin(), key_col->begin()));
      auto zip_end =
          ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), key_col->end()));
      auto max_elem =
          ::thrust::max_element(execution_context.device_policy,
                                zip_begin,
                                zip_end,
                                tupleCompare(interop_buffer_info.invalid_key, null_val));
      if (max_elem == zip_end ||
          ::thrust::get<1>(*max_elem) == interop_buffer_info.invalid_key) {
        val = null_val;
      } else {
        val = ::thrust::get<0>(*max_elem);
      }
    } else {
      auto max_elem = ::thrust::max_element(execution_context.device_policy,
                                            col->begin(),
                                            col->end(),
                                            nullCompare(null_val));
      // the < 0 check below is to handle the special case where all values are null. The
      // thrust implementation of max_element here sets an initial value of
      // std::numerical_limits<T>::min() with an iterator offset of -1. See
      // <thrust/system/detail/generic/extrema.inl>::max_element
      // If all the elements are null, the nullCompare() check will always return false,
      // which means the dummy initial item created by thrust is considered the min, so
      // the -1 is returned as the iterator offset from col->begin().
      if (max_elem == col->end() || max_elem - col->begin() < 0) {
        val = null_val;
      } else {
        val = *max_elem;
      }
    }
    if (val == null_val) {
      val = getNullValue<T>();
    }
    return getReturnVal(input_info.type_info, val);
  }
};

template <>
AggDataList MaximumEval<int64_t>::getReturnVal(const SQLTypeInfo& type_info,
                                               const int64_t& val) {
  if (type_info.is_decimal()) {
    DecimalConverter conv(type_info.get_scale());
    return {std::make_shared<AnyDataType>(QueryDataType::DOUBLE, conv(val))};
  }
  return {std::make_shared<AnyDataType>(
      TypeToQueryDataTypeSelector<int64_t>::getQueryDataType(), val)};
}
}  // namespace

template <>
void AggMinMaxOpEvaluator<AggMaxOp>::runOp(
    const InteropBufferInfo& interop_buffer_info,
    const LayoutAttrInfo& input_info,
    const QueryDataType column_data_type,
    const std::shared_ptr<ThrustBufferColumn<int64_t>>& key_col) {
  ThrustOpEvaluator::runMultiTypeOp<MaximumEval>(
      column_data_type, interop_buffer_info, input_info, key_col);
}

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
    DecimalConverter conv(type_info.get_scale());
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

/******************** SQDIFFSUM evaluation ********************/
namespace {

template <typename T, int NUM_ELEMS = 1>
struct SqDiffSumEval {
  struct isNull {
    const T null_val;
    isNull(const T null_val) : null_val{null_val} {}
    __host__ __device__ bool operator()(const T& v) const {
      if (v == null_val) {
        return true;
      }
      return false;
    }
  };

  // squarediff<T> computes the squared difference from a value
  template <typename FType>
  struct squarediff : public isNull {
    FType val;
    squarediff(const FType& val, const T null_val) : isNull(null_val), val{val} {}

    __host__ __device__ FType operator()(const T& x) const {
      if (isNull::operator()(x)) {
        return FType(0);
      }
      auto diff = static_cast<FType>(x) - val;
      return diff * diff;
    }
  };

  template <typename FType>
  struct keysquareddiff : public squarediff<FType> {
    const int64_t invalid_key;

    keysquareddiff(const int64_t invalid_key, const FType& val, const T null_val)
        : squarediff<FType>(val, null_val), invalid_key{invalid_key} {}

    __host__ __device__ FType operator()(const ::thrust::tuple<T, int64_t>& val) const {
      if (::thrust::get<1>(val) == invalid_key) {
        return FType(0);
      }

      return squarediff<FType>::operator()(::thrust::get<0>(val));
    }
  };

  static AggDataList eval(DataMgrThrustContext& execution_context,
                          const InteropBufferInfo& interop_buffer_info,
                          const LayoutAttrInfo& input_info,
                          const std::shared_ptr<ThrustBufferColumn<int64_t>>& key_col,
                          const AnyDataType& mean) {
    using OutType = typename FloatingPtTypeSelector<T>::type;
    OutType val{0};
    auto col = createThrustBufferColumn<T, NUM_ELEMS>(
        interop_buffer_info.mapped_buffer_descriptor,
        input_info.attr_name,
        input_info.buffer_layout);
    auto const null_val = getNullValueFromTypeInfo<T>(input_info.type_info);
    auto mean_val = mean.getVal<OutType>();
    if (isNullValue(mean_val)) {
      val = mean_val;
    } else {
      if (key_col) {
        auto zip_begin = ::thrust::make_zip_iterator(
            ::thrust::make_tuple(col->begin(), key_col->begin()));
        auto zip_end =
            ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), key_col->end()));
        val = ::thrust::transform_reduce(
            execution_context.device_policy,
            zip_begin,
            zip_end,
            keysquareddiff<OutType>(interop_buffer_info.invalid_key, mean_val, null_val),
            OutType(0),
            ::thrust::plus<OutType>());
      } else {
        val = ::thrust::transform_reduce(execution_context.device_policy,
                                         col->begin(),
                                         col->end(),
                                         squarediff<OutType>(mean_val, null_val),
                                         OutType(0),
                                         ::thrust::plus<OutType>());
      }
    }
    return {std::make_shared<AnyDataType>(
        TypeToQueryDataTypeSelector<OutType>::getQueryDataType(), val)};
  }
};

template <>
struct SqDiffSumEval<int64_t> {
  struct isNull {
    const int64_t null_val;
    isNull(const int64_t null_val) : null_val{null_val} {}
    __host__ __device__ bool operator()(const int64_t& v) const {
      if (v == null_val) {
        return true;
      }
      return false;
    }
  };

  // squarediff<int64_t> computes the squared difference from a value
  struct squarediff : public isNull {
    double val;
    DecimalConverter conv;
    const bool conv_decimal;
    squarediff(const double val, const SQLTypeInfo& type_info)
        : isNull(getNullValueFromTypeInfo<int64_t>(type_info))
        , val{val}
        , conv(type_info.get_scale())
        , conv_decimal{type_info.is_decimal()} {}

    __host__ __device__ double operator()(const int64_t& x) const {
      if (isNull::operator()(x)) {
        return double(0);
      }
      auto diff = (conv_decimal ? conv(x) : static_cast<double>(x)) - val;
      return diff * diff;
    }
  };

  struct keysquareddiff : public squarediff {
    const int64_t invalid_key;

    keysquareddiff(const int64_t invalid_key,
                   const double& val,
                   const SQLTypeInfo& type_info)
        : squarediff(val, type_info), invalid_key{invalid_key} {}

    __host__ __device__ double operator()(
        const ::thrust::tuple<int64_t, int64_t>& val) const {
      if (::thrust::get<1>(val) == invalid_key) {
        return double(0);
      }

      return squarediff::operator()(::thrust::get<0>(val));
    }
  };

  static AggDataList eval(DataMgrThrustContext& execution_context,
                          const InteropBufferInfo& interop_buffer_info,
                          const LayoutAttrInfo& input_info,
                          const std::shared_ptr<ThrustBufferColumn<int64_t>>& key_col,
                          const AnyDataType& mean) {
    double val{0.0};
    auto col =
        createThrustBufferColumn<int64_t>(interop_buffer_info.mapped_buffer_descriptor,
                                          input_info.attr_name,
                                          input_info.buffer_layout);
    auto mean_val = mean.getVal<double>();
    if (isNullValue(mean_val)) {
      val = mean_val;
    } else {
      if (key_col) {
        auto zip_begin = ::thrust::make_zip_iterator(
            ::thrust::make_tuple(col->begin(), key_col->begin()));
        auto zip_end =
            ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), key_col->end()));
        val = ::thrust::transform_reduce(execution_context.device_policy,
                                         zip_begin,
                                         zip_end,
                                         keysquareddiff(interop_buffer_info.invalid_key,
                                                        mean.getVal<double>(),
                                                        input_info.type_info),
                                         double(0),
                                         ::thrust::plus<double>());
      } else {
        val = ::thrust::transform_reduce(
            execution_context.device_policy,
            col->begin(),
            col->end(),
            squarediff(mean.getVal<double>(), input_info.type_info),
            double(0),
            ::thrust::plus<double>());
      }
    }
    return {std::make_shared<AnyDataType>(QueryDataType::DOUBLE, val)};
  }
};  // namespace

}  // namespace

void AggSqDiffSumEvaluator::runOp(
    const InteropBufferInfo& interop_buffer_info,
    const LayoutAttrInfo& input_info,
    const QueryDataType column_data_type,
    const std::shared_ptr<ThrustBufferColumn<int64_t>>& key_col) {
  CHECK(avg_result_);
  ThrustOpEvaluator::runMultiTypeOp<SqDiffSumEval>(
      column_data_type, interop_buffer_info, input_info, key_col, *avg_result_);
}

/********************* DISTINCT evaluation *********************/
namespace {
template <typename T, int NUM_ELEMS = 1>
struct DistinctEval {
  static AggDataList getReturnVal(const SQLTypeInfo& type_info,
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
                                     is_valid(interop_buffer_info.invalid_key));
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
                        is_valid(interop_buffer_info.invalid_key));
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
    DecimalConverter conv(type_info.get_scale());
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

void AggDistinctEvaluator::runOp(
    const InteropBufferInfo& interop_buffer_info,
    const LayoutAttrInfo& input_info,
    const QueryDataType column_data_type,
    const std::shared_ptr<ThrustBufferColumn<int64_t>>& key_col) {
  ThrustOpEvaluator::runMultiTypeOp<DistinctEval>(
      column_data_type, interop_buffer_info, input_info, key_col);
}

/*************** DISTINCT_HISTOGRAM evaluation *****************/
namespace {
template <typename T, int NUM_ELEMS = 1>
struct DistinctHistogramEval {
  static AggDataList getReturnVal(const SQLTypeInfo& type_info,
                                  const T* result_vec,
                                  const uint32_t* result_cnt_vec,
                                  const size_t num_results) {
// TODO(croot): use data mgr to allocate these extra arrays
#ifdef HAVE_CUDA
    std::vector<T> h_results(num_results);
    std::vector<uint32_t> h_results_cnt(num_results);

    // NOTE: cuMemcpy is much faster than thrust copy routines such as
    // std::vector<T>(result_vec.begin(), new_ends.first)) This is likely because the
    // std::vector copy does an iteration through the iterators. A direct memcpy is
    // much, much faster.
    cuMemcpyDtoH(&h_results[0], (CUdeviceptr)result_vec, num_results * sizeof(T));
    cuMemcpyDtoH(
        &h_results_cnt[0], (CUdeviceptr)result_cnt_vec, num_results * sizeof(uint32_t));
#else
    std::vector<T> h_results(result_vec, result_vec + num_results);
    std::vector<uint32_t> h_results_cnt(result_cnt_vec, result_cnt_vec + num_results);
#endif  // HAVE_CUDA

    return {std::make_shared<AnyDataType>(std::move(h_results)),
            std::make_shared<AnyDataType>(std::move(h_results_cnt))};
  }

  struct QuantileMedianIndices {
    double qdiff_;
    double half_qdiff_;
    QuantileMedianIndices(const double quantile_diff)
        : qdiff_(quantile_diff), half_qdiff_(quantile_diff / 2.0) {}

    __host__ __device__ uint32_t operator()(const uint32_t val) {
      return uint32_t(ceil(double(val) * qdiff_ + half_qdiff_));
    }
  };

  struct QuantileIndexOffset {
    uint32_t half_qdiff_;
    uint32_t data_sz_;
    QuantileIndexOffset(const double quantile_diff, const uint32_t data_sz)
        : half_qdiff_(ceil(quantile_diff / 2.0)), data_sz_(data_sz - 1) {}
    __host__ __device__ uint32_t operator()(const uint32_t val) {
      return min(data_sz_, val + half_qdiff_);
    }
  };

  static AggDataList eval(DataMgrThrustContext& execution_context,
                          const InteropBufferInfo& interop_buffer_info,
                          const LayoutAttrInfo& input_info,
                          const std::shared_ptr<ThrustBufferColumn<int64_t>>& key_col,
                          const AggDistinctHistogramProps& props) {
    // NOTE; not using count as a dependency here because we need the individual counts
    // per gpu. If we grabbed the count as a dependency we'd get the total of all
    // the entire distributed set.
    uint32_t num_items = 0;
    if (key_col) {
      num_items = ::thrust::count_if(execution_context.device_policy,
                                     key_col->begin(),
                                     key_col->end(),
                                     is_valid(interop_buffer_info.invalid_key));
    } else {
      num_items = interop_buffer_info.layout_buffer->getLayoutManager().numItems(
          input_info.buffer_layout);
    }

    if (!num_items) {
      return {std::make_shared<AnyDataType>(std::vector<T>()),
              std::make_shared<AnyDataType>(std::vector<uint32_t>())};
    }

    //
    // The following is an example of what the data looks like after each step
    // of building the histogram.
    //
    // Let's start with this example:
    // distinct_vec =    [ 1, 5, 3, 10, 8, 5, 10, 6, 7, 3, 1, 1]
    //
    // Ater sorting:
    // distinct_vec =    [ 1, 1, 1, 3, 3, 5, 5, 6, 7, 8, 10, 10]
    //
    // After reduce by key: // uses a const iterator (which means all 1 values)
    // result_vec =    [ 1, 3, 5, 6, 7, 8, 10]
    // result_cnt_vec = [ 3, 2, 2, 1, 1, 1,  2]
    //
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
                        is_valid(interop_buffer_info.invalid_key));
    } else {
      ::thrust::copy(execution_context.device_policy,
                     col->begin(),
                     col->end(),
                     distinct_vec.begin());
    }

    ::thrust::sort(
        execution_context.device_policy, distinct_vec.begin(), distinct_vec.end());

    auto const num_results = ::thrust::inner_product(execution_context.device_policy,
                                                     distinct_vec.begin(),
                                                     distinct_vec.end() - 1,
                                                     distinct_vec.begin() + 1,
                                                     size_t(1),
                                                     ::thrust::plus<size_t>(),
                                                     ::thrust::not_equal_to<T>());

    auto final_num_results = num_results;

    auto result_vec = make_device_vector_from_context<T>(execution_context, num_results);
    auto result_cnt_vec =
        make_device_vector_from_context<uint32_t>(execution_context, num_results);
    auto new_ends = ::thrust::reduce_by_key(execution_context.device_policy,
                                            distinct_vec.begin(),
                                            distinct_vec.end(),
                                            ::thrust::make_constant_iterator(1),
                                            result_vec.begin(),
                                            result_cnt_vec.begin());

    CHECK_EQ(static_cast<size_t>(new_ends.first - result_vec.begin()), num_results);

    T* vals_to_use;
    uint32_t* cnts_to_use;

    auto reduced_vals = make_device_vector_from_context<T>(execution_context);
    auto reduced_cnts = make_device_vector_from_context<uint32_t>(execution_context);
    if (props.approximate && num_results > props.num_bins) {
      auto final_reduce_size = props.num_bins;
      // The following algorithm is the following:
      // We'll quantile the input set of data according to the number of bins we want to
      // use to make the approximation. To build out these quantiles, we'll determine
      // approximately how many values should be in each bin. We'll take the median
      // value in each bin to be the new "approximate" value for the bin, and we'll
      // collapse all the counts for each bin accordingly. Because the input data is
      // already histogram-binned, we're working around that datastructure, which is a
      // little tricky.
      //
      // TODO(croot): we may be overcomplicating this by doing the lookups against the
      // unique values and their respective counts. Why don't we lookup directly in the
      // original values? That would certainly be easier. The caveat being that every
      // bin would have the exact same # of values in the end. Maybe that would be ok
      //
      // We'll keep using the above example input data to illustrate what's being done
      // here. result_vec =    [ 1, 3, 5, 6, 7, 8, 10] result_cnt_vec = [ 3, 2, 2, 1, 1,
      // 1, 2]
      //
      // We'll maintain 2 examples here to illustrate. One where we take the above
      // inputs and reduce to 2 & 10 examples.
      //
      // after inclusive_scan:
      // result_cnt_vec = [ 3, 5, 7, 8, 9, 10, 12]
      ::thrust::inclusive_scan(execution_context.device_policy,
                               result_cnt_vec.begin(),
                               result_cnt_vec.end(),
                               result_cnt_vec.begin());

      const double quantile_diff =
          (static_cast<double>(num_items) - 1) / static_cast<double>(final_reduce_size);

      auto bin_indices =
          make_device_vector_from_context<uint32_t>(execution_context, final_reduce_size);
      auto input_indices =
          make_device_vector_from_context<uint32_t>(execution_context, final_reduce_size);

      // We're first going to calculate the median value for each bin. The index for the
      // median value will therefore = curridx * quantile_diff + 0.5*quantile_diff
      // Example 1: bin_indices = [ 0, 1 ]
      //
      // Example 2:
      // bin_indices = [ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 ]
      ::thrust::sequence(
          execution_context.device_policy, bin_indices.begin(), bin_indices.end());

      // Example 1:
      // quantile_diff = 12 - 1 / 2 = 5.5
      // bin_indices = [ 3, 8 ]
      //
      // Example 2:
      // quantile_diff = 12 - 1 / 10 = 1.1
      // bin_indices = [ 1, 2, 3, 4, 5, 7, 8, 9, 10, 11 ]
      ::thrust::transform(execution_context.device_policy,
                          bin_indices.begin(),
                          bin_indices.end(),
                          bin_indices.begin(),
                          QuantileMedianIndices(quantile_diff));

      // Example 1:
      // input_indices = [ 1, 4 ]
      //
      // Example 2:
      // input_indices = [ 0, 0, 1, 1, 2, 3, 4, 5, 6, 6]
      ::thrust::upper_bound(execution_context.device_policy,
                            result_cnt_vec.begin(),
                            result_cnt_vec.end(),
                            bin_indices.begin(),
                            bin_indices.end(),
                            input_indices.begin());

      // Because of the initial histogram, we can have duplicates here, so we need to
      // clear those out
      //
      // Example 1:
      // bin_indices = [ 3, 8 ]
      // input_indices = [ 1, 4 ]
      //
      // Example 2:
      // bin_indices = [ 2, 4, 5, 7, 8, 9, 11]
      // input_indices = [ 0, 1, 2, 3, 4, 5, 6]
      auto new_ends = ::thrust::unique_by_key(execution_context.device_policy,
                                              input_indices.rbegin(),
                                              input_indices.rend(),
                                              bin_indices.rbegin());
      auto offset = new_ends.first - input_indices.rbegin();
      auto inv_offset = final_reduce_size - offset;
      auto qstart = bin_indices.begin() + inv_offset;
      auto qend = bin_indices.end();
      auto lstart = input_indices.begin() + inv_offset;
      auto lend = input_indices.end();

      // update the final reduce size according to any duplicate purging
      final_reduce_size = offset;

      // resize the approximate return values and counts
      reduced_cnts.resize(final_reduce_size);
      reduced_vals.resize(final_reduce_size);

      // Now gather the estimated values from the initial unique values:
      // Example 1:
      // reduced_vals = [ 3, 7 ]
      //
      // Example 2:
      // reduced_vals = [ 1, 3, 5, 6, 7, 8, 10 ]
      ::thrust::gather(execution_context.device_policy,
                       lstart,
                       lend,
                       result_vec.begin(),
                       reduced_vals.begin());

      // Now offset the initial bin indices to get to the end of the bin.
      // From the end of the bin we'll get the count. This will be used to suggest
      // how many values are in that bin
      // Example 1:
      // bin_indices = [6, 11]
      //
      // Example 2:
      // bin_indices = [3, 5, 6, 8, 9, 10, 11]
      ::thrust::transform(execution_context.device_policy,
                          qstart,
                          qend,
                          qstart,
                          QuantileIndexOffset(quantile_diff, num_items));

      // Now gather the counts for each index
      // First, let's grab the indices from the counts to use
      // Example 1:
      // input_indices = [2, 6]
      //
      // Example 2:
      // input_indices = [ 0, 1, 2, 3, 4, 5, 6 ]
      ::thrust::lower_bound(execution_context.device_policy,
                            result_cnt_vec.begin(),
                            result_cnt_vec.end(),
                            qstart,
                            qend,
                            lstart);

      // Now gather the count values
      // Example 1:
      // reduce_cnts = [7, 12]
      //
      // Example 2
      // reduce_cnts = [ 3, 5, 7, 8, 9, 10, 12]
      ::thrust::gather(execution_context.device_policy,
                       lstart,
                       lend,
                       result_cnt_vec.begin(),
                       reduced_cnts.begin());

      // Because of the initial histogram, again we can have duplicates here, so we need
      // to clear those out. This should be ok for approximates
      auto reduced_new_ends = ::thrust::unique_by_key(execution_context.device_policy,
                                                      reduced_cnts.begin(),
                                                      reduced_cnts.end(),
                                                      reduced_vals.begin());
      auto red_vals_start = reduced_vals.begin();
      auto red_vals_end = reduced_new_ends.second;
      auto red_cnts_start = reduced_cnts.begin();
      auto red_cnts_end = reduced_new_ends.first;
      final_reduce_size = red_vals_end - red_vals_start;

      // Now invert the initial inclusive_scan:
      // Example 1:
      // reduced_cnts = [7, 5]
      //
      // Example 2:
      // reduced_cnts = [3, 2, 2, 1, 1, 1, 2]
      ::thrust::adjacent_difference(
          execution_context.device_policy, red_cnts_start, red_cnts_end, red_cnts_start);

      // So in the end
      // Example 1:
      // reduced_vals = [1, 6]
      // reduced_cnts = [7, 5]
      //
      // Example 2:
      // reduced_vals = [ 1, 3, 5, 6, 7, 8, 10 ]
      // reduced_cnts = [3, 2, 2, 1, 1, 1, 2]
      final_num_results = final_reduce_size;
      vals_to_use = ::thrust::raw_pointer_cast(reduced_vals.data());
      cnts_to_use = ::thrust::raw_pointer_cast(reduced_cnts.data());
    } else {
      vals_to_use = ::thrust::raw_pointer_cast(result_vec.data());
      cnts_to_use = ::thrust::raw_pointer_cast(result_cnt_vec.data());
    }

    return getReturnVal(
        input_info.type_info, vals_to_use, cnts_to_use, final_num_results);
  }
};

template <>
AggDataList DistinctHistogramEval<int64_t>::getReturnVal(const SQLTypeInfo& type_info,
                                                         const int64_t* result_vec,
                                                         const uint32_t* result_cnt_vec,
                                                         const size_t num_results) {
#ifdef HAVE_CUDA
  // TODO(croot): use data mgr to allocate these extra arrays
  std::vector<int64_t> h_results(num_results);
  std::vector<uint32_t> h_results_cnt(num_results);

  // NOTE: cuMemcpy is much faster than thrust copy routines such as
  // std::vector<T>(result_vec.begin(), new_ends.first)) This is likely because the
  // std::vector copy does an iteration through the iterators. A direct memcpy is much,
  // much faster.
  cuMemcpyDtoH(&h_results[0], (CUdeviceptr)result_vec, num_results * sizeof(int64_t));
  cuMemcpyDtoH(
      &h_results_cnt[0], (CUdeviceptr)result_cnt_vec, num_results * sizeof(uint32_t));
#else
  std::vector<int64_t> h_results(result_vec, result_vec + num_results);
  std::vector<uint32_t> h_results_cnt(result_cnt_vec, result_cnt_vec + num_results);
#endif  // HAVE_CUDA

  if (type_info.is_decimal()) {
    DecimalConverter conv(type_info.get_scale());
    std::vector<double> conv_h_results(num_results);
    // TODO(croot): multi-thread this conversion or use thrust, or do one or the other
    // depending on available memory? Right now I'm making the assumption that the
    // cardinality of a decimal column will be small, in which case this conversion will
    // be quick.
    std::transform(h_results.begin(),
                   h_results.end(),
                   conv_h_results.begin(),
                   [&conv](const int64_t v) { return conv(v); });
    return {std::make_shared<AnyDataType>(std::move(conv_h_results)),
            std::make_shared<AnyDataType>(std::move(h_results_cnt))};
  }

  return {std::make_shared<AnyDataType>(std::move(h_results)),
          std::make_shared<AnyDataType>(std::move(h_results_cnt))};
}
}  // namespace

void AggDistinctHistogramEvaluator::runOp(
    const InteropBufferInfo& interop_buffer_info,
    const LayoutAttrInfo& input_info,
    const QueryDataType column_data_type,
    const std::shared_ptr<ThrustBufferColumn<int64_t>>& key_col) {
  ThrustOpEvaluator::runMultiTypeOp<DistinctHistogramEval>(
      column_data_type, interop_buffer_info, input_info, key_col, props_);
}

/******************** QUANTILE evaluation **********************/
namespace {

template <typename T, typename TT>
void find_quantiles(DataMgrThrustContext& execution_context,
                    std::vector<T>& quantiles,
                    const AggQuantileProps& props,
                    const std::vector<T>& vals,
                    const AnyDataType& distinct_cnts) {
  auto const& cnts = distinct_cnts.getVectorRef<TT>();
  auto thrust_cnts =
      make_device_vector_from_context<TT>(execution_context, distinct_cnts.size());
#ifdef HAVE_CUDA
  cuMemcpyHtoD((CUdeviceptr)::thrust::raw_pointer_cast(thrust_cnts.data()),
               &cnts[0],
               cnts.size() * sizeof(TT));
#else
  ::thrust::copy(
      execution_context.device_policy, cnts.begin(), cnts.end(), thrust_cnts.begin());
#endif  // HAVE_CUDA
  ::thrust::inclusive_scan(execution_context.device_policy,
                           thrust_cnts.begin(),
                           thrust_cnts.end(),
                           thrust_cnts.begin());
  const uint32_t population_size = thrust_cnts[thrust_cnts.size() - 1];
  if (population_size == 1) {
    quantiles.resize(quantiles.size() + props.num_quantiles - 1, vals[0]);
  } else {
    auto const population_size_d = static_cast<double>(population_size);
    const double quantile_diff =
        (population_size_d - 1) / std::max(static_cast<double>(props.num_quantiles), 1.0);
    double curr_quantile = quantile_diff;
    for (decltype(props.num_quantiles) i = 0; i < props.num_quantiles - 1;
         ++i, curr_quantile += quantile_diff) {
      auto const quantile_idx = static_cast<TT>(std::ceil(curr_quantile));
      auto const range = ::thrust::equal_range(execution_context.device_policy,
                                               thrust_cnts.begin(),
                                               thrust_cnts.end(),
                                               quantile_idx);
      auto const idx1 = range.first - thrust_cnts.begin();
      auto const value0 = vals[idx1];
      if (range.first != range.second) {
        CHECK(range.second != thrust_cnts.end());
        auto const value1 = vals[idx1 + 1];
        quantiles.push_back(value0 +
                            (value1 - value0) *
                                (curr_quantile - static_cast<double>(quantile_idx) + 1));
      } else {
        quantiles.push_back(value0);
      }
    }
  }
}

template <typename T, int NUM_ELEMS = 1>
struct QuantileEval {
  static AggDataList eval(DataMgrThrustContext& execution_context,
                          const AggQuantileProps& props,
                          const AnyDataType& distinct_vals,
                          const AnyDataType& distinct_cnts) {
    auto const& vals = distinct_vals.getVectorRef<T>();
    if (!vals.size()) {
      return {};
    }

    std::vector<T> quantiles;
    if (props.num_quantiles == 1) {
      quantiles = {distinct_vals.getValAtIndex<T>(0)};
    } else {
      if (props.include_extrema) {
        quantiles.push_back(distinct_vals.getValAtIndex<T>(0));
      }

      auto thrust_vals =
          make_device_vector_from_context<T>(execution_context, vals.size());
#ifdef HAVE_CUDA
      cuMemcpyHtoD((CUdeviceptr)::thrust::raw_pointer_cast(thrust_vals.data()),
                   &vals[0],
                   vals.size() * sizeof(T));
#else
      ::thrust::copy(
          execution_context.device_policy, vals.begin(), vals.end(), thrust_vals.begin());
#endif  // HAVE_CUDA
      if (distinct_cnts.getType() == QueryDataType::UINT) {
        find_quantiles<T, uint32_t>(
            execution_context, quantiles, props, vals, distinct_cnts);
      } else {
        find_quantiles<T, int>(execution_context, quantiles, props, vals, distinct_cnts);
      }

      if (props.include_extrema) {
        quantiles.push_back(distinct_vals.getValAtIndex<T>(distinct_vals.size() - 1));
        CHECK_EQ(quantiles.size(), static_cast<size_t>(props.num_quantiles) + 1);
      } else {
        CHECK_EQ(quantiles.size(), static_cast<size_t>(props.num_quantiles) - 1);
      }
    }

    return {std::make_shared<AnyDataType>(quantiles)};
  }
};
}  // namespace
void AggQuantileEvaluator::runOpFromHistogramResults(
    const std::vector<std::shared_ptr<AnyDataType>>& distinct_histogram_results) {
  ThrustDepResultOpEvaluator::runMultiTypeOp<QuantileEval>(
      distinct_histogram_results[0]->getType(),
      props_,
      *distinct_histogram_results[0],
      *distinct_histogram_results[1]);
}

/****************** TOPK/BOTTOMK evaluation ********************/
namespace {
template <typename T, int NUM_ELEMS = 1>
struct TopBottomKEval {
  static AggDataList eval(DataMgrThrustContext& execution_context,
                          const bool ascending,
                          const uint16_t k,
                          const AnyDataType& distinct_vals,
                          const AnyDataType& distinct_cnts) {
    auto const& vals = distinct_vals.getVectorRef<T>();
    if (vals.size() < k) {
      return {std::make_shared<AnyDataType>(vals)};
    }

    auto thrust_vals = make_device_vector_from_context<T>(execution_context, vals.size());
#ifdef HAVE_CUDA
    cuMemcpyHtoD((CUdeviceptr)::thrust::raw_pointer_cast(thrust_vals.data()),
                 &vals[0],
                 vals.size() * sizeof(T));
#else
    ::thrust::copy(
        execution_context.device_policy, vals.begin(), vals.end(), thrust_vals.begin());
#endif  // HAVE_CUDA

    if (distinct_cnts.getType() == QueryDataType::UINT) {
      auto const& cnts = distinct_cnts.getVectorRef<uint32_t>();
      auto thrust_cnts = make_device_vector_from_context<uint32_t>(execution_context,
                                                                   distinct_cnts.size());
#ifdef HAVE_CUDA
      cuMemcpyHtoD((CUdeviceptr)::thrust::raw_pointer_cast(thrust_cnts.data()),
                   &cnts[0],
                   cnts.size() * sizeof(uint32_t));
#else
      ::thrust::copy(
          execution_context.device_policy, cnts.begin(), cnts.end(), thrust_cnts.begin());
#endif  // HAVE_CUDA
      if (ascending) {
        ::thrust::sort_by_key(execution_context.device_policy,
                              thrust_cnts.begin(),
                              thrust_cnts.end(),
                              thrust_vals.begin(),
                              ::thrust::less<uint32_t>());
      } else {
        ::thrust::sort_by_key(execution_context.device_policy,
                              thrust_cnts.begin(),
                              thrust_cnts.end(),
                              thrust_vals.begin(),
                              ::thrust::greater<uint32_t>());
      }
    } else {
      auto const& cnts = distinct_cnts.getVectorRef<int>();
      auto thrust_cnts = make_device_vector_from_context<uint32_t>(execution_context,
                                                                   distinct_cnts.size());
#ifdef HAVE_CUDA
      cuMemcpyHtoD((CUdeviceptr)::thrust::raw_pointer_cast(thrust_cnts.data()),
                   &cnts[0],
                   cnts.size() * sizeof(int));
#else
      ::thrust::copy(
          execution_context.device_policy, cnts.begin(), cnts.end(), thrust_cnts.begin());
#endif  // HAVE_CUDA
      if (ascending) {
        ::thrust::sort_by_key(execution_context.device_policy,
                              thrust_cnts.begin(),
                              thrust_cnts.end(),
                              thrust_vals.begin(),
                              ::thrust::less<int>());
      } else {
        ::thrust::sort_by_key(execution_context.device_policy,
                              thrust_cnts.begin(),
                              thrust_cnts.end(),
                              thrust_vals.begin(),
                              ::thrust::greater<int>());
      }
    }

    std::vector<T> h_results(k);
#ifdef HAVE_CUDA
    cuMemcpyDtoH(&h_results[0],
                 (CUdeviceptr)::thrust::raw_pointer_cast(thrust_vals.data()),
                 k * sizeof(T));
#else
    ::thrust::copy(thrust_vals.begin(), thrust_vals.begin() + k, h_results.begin());
#endif  // HAVE_CUDA
    return {std::make_shared<AnyDataType>(std::move(h_results))};
  }
};
}  // namespace

void AggTopBottomKEvaluator::runOpFromDepResults(const OpEvaluatorShPtr& dep_op) {
  // Note: dep_op should have already been properly validated by the time we get here
  CHECK(dep_op);
  CHECK(dep_op->getOpType() == OpType::kDistinctHistogram);
  auto const& results = dep_op->getResults();
  AggDistinctHistogramEvaluator::validateData(results);
  ThrustDepResultOpEvaluator::runMultiTypeOp<TopBottomKEval>(
      results[0]->getType(), asc_, k_, *results[0], *results[1]);
}

}  // namespace QueryRenderer
