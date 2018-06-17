#include "../AggXformOp.h"

#include "../../../Utils/NumericUtils.h"
#include "../../../Utils/thrust/ThrustGLBufferAttrItr.h"

#include <thrust/binary_search.h>
#include <thrust/device_vector.h>
#include <thrust/execution_policy.h>
#include <thrust/extrema.h>
#include <thrust/reduce.h>
#include <thrust/unique.h>

namespace QueryRenderer {

void thrust::ThrustOpEvaluator::runOp(std::shared_ptr<ThrustOpEvaluator>& op_evaluator,
                                      const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                                      const size_t numbytes,
                                      const CudaMappedBuffers::InputInfo& inputinfo,
                                      const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                                      const std::shared_ptr<int64_t>& invalidkey) {
  CHECK(op_evaluator);
  const auto& attrInfo = inputinfo.dataLayout->getAttributeInfo(inputinfo.attrName);
  const auto dataType = convertToQueryDataType(attrInfo.type);
  auto offset = buf->getOffsetBytes(inputinfo.dataLayout);
  auto dataPtr = thrustDataPtr + offset;
  auto bytestouse = buf->getNumUsedBytes(inputinfo.dataLayout);

  std::shared_ptr<thrust::ThrustVboColumn<int64_t>> keycol;
  if (invalidkey && inputinfo.dataLayout->hasAttribute("key") &&
      inputinfo.dataLayout->getAttributeType("key") == ::Rendering::GL::Resources::GLBufferAttrType::INT64) {
    keycol = thrust::getThrustVboColumn<int64_t>(dataPtr, bytestouse, "key", inputinfo.dataLayout);
  }

  try {
    op_evaluator->runOp(dataPtr, bytestouse, inputinfo, dataType, buf, keycol);
  } catch (::thrust::system_error& err) {
    throw std::runtime_error(err.what());
  }
}

namespace {

struct is_valid {
  const int64_t invalid_key_;
  is_valid(const int64_t invalidkey) : invalid_key_(invalidkey) {}
  __host__ __device__ bool operator()(const int64_t& val) { return val != invalid_key_; }
};

}  // namespace

/*********************** COUNT evaluator ***********************/
void AggCountOp::Evaluator::runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                                  const size_t numbytes,
                                  const CudaMappedBuffers::InputInfo& inputinfo,
                                  const QueryDataType columnDataType,
                                  const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                                  const std::shared_ptr<thrust::ThrustVboColumn<int64_t>>& keyCol) {
  uint32_t val(0);
  if (keyCol) {
    val = ::thrust::count_if(::thrust::device, keyCol->begin(), keyCol->end(), is_valid(invalid_key_));
  } else {
    val = buf->numItems(inputinfo.dataLayout);
  }
  results_ = {std::make_shared<AnyDataType>(QueryDataType::UINT, val)};
}

/*********************** VALID evaluation ***********************/
namespace {
template <typename T, int numElems = 1>
struct ValidEval {
  struct is_key_notnull {
    const int64_t _invalidkey;
    const T _nullval;

    is_key_notnull(const int64_t invalidkey, const T nullval) : _invalidkey(invalidkey), _nullval(nullval) {}

    __host__ __device__ bool operator()(const ::thrust::tuple<T, int64_t>& val) const {
      return ::thrust::get<1>(val) != _invalidkey && ::thrust::get<0>(val) != _nullval;
    }
  };

  struct is_not_null {
    const T _nullval;

    is_not_null(T nullval) : _nullval(nullval) {}

    __host__ __device__ bool operator()(const T& val) { return val != _nullval; }
  };

  static AggDataList eval(const int64_t invalidkey,
                          const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                          const size_t numbytes,
                          const CudaMappedBuffers::InputInfo& inputinfo,
                          const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                          const std::shared_ptr<thrust::ThrustVboColumn<int64_t>>& keyCol) {
    uint32_t val(0);
    auto col =
        thrust::getThrustVboColumn<T, numElems>(thrustDataPtr, numbytes, inputinfo.attrName, inputinfo.dataLayout);
    const auto nullval = getNullValue<T>(inputinfo.typeInfo);
    if (keyCol) {
      auto zip_begin = ::thrust::make_zip_iterator(::thrust::make_tuple(col->begin(), keyCol->begin()));
      auto zip_end = ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), keyCol->end()));
      val = ::thrust::count_if(::thrust::device, zip_begin, zip_end, is_key_notnull(invalidkey, nullval));
    } else {
      val = ::thrust::count_if(::thrust::device, col->begin(), col->end(), is_not_null(nullval));
    }
    return {std::make_shared<AnyDataType>(QueryDataType::UINT, val)};
  }
};

}  // namespace

void AggValidOp::Evaluator::runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                                  const size_t numbytes,
                                  const CudaMappedBuffers::InputInfo& inputinfo,
                                  const QueryDataType columnDataType,
                                  const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                                  const std::shared_ptr<thrust::ThrustVboColumn<int64_t>>& keyCol) {
  ThrustOpEvaluator::runMultiTypeOp<ValidEval>(columnDataType, thrustDataPtr, numbytes, inputinfo, buf, keyCol);
}

/********************** MISSING evaluation **********************/
namespace {

template <typename T, int numElems = 1>
struct MissingEval {
  struct is_key_null {
    const int64_t _invalidkey;
    const T _nullval;

    is_key_null(const int64_t invalidkey, const T nullval) : _invalidkey(invalidkey), _nullval(nullval) {}

    __host__ __device__ bool operator()(const ::thrust::tuple<T, int64_t>& val) const {
      return ::thrust::get<1>(val) != _invalidkey && ::thrust::get<0>(val) == _nullval;
    }
  };

  struct is_null {
    const T _nullval;

    is_null(T nullval) : _nullval(nullval) {}

    __host__ __device__ bool operator()(const T& val) { return val == _nullval; }
  };

  static AggDataList eval(const int64_t invalidkey,
                          const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                          const size_t numbytes,
                          const CudaMappedBuffers::InputInfo& inputinfo,
                          const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                          const std::shared_ptr<thrust::ThrustVboColumn<int64_t>>& keyCol) {
    uint32_t val(0);
    auto col =
        thrust::getThrustVboColumn<T, numElems>(thrustDataPtr, numbytes, inputinfo.attrName, inputinfo.dataLayout);
    const auto nullval = getNullValue<T>(inputinfo.typeInfo);
    if (keyCol) {
      auto zip_begin = ::thrust::make_zip_iterator(::thrust::make_tuple(col->begin(), keyCol->begin()));
      auto zip_end = ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), keyCol->end()));
      val = ::thrust::count_if(::thrust::device, zip_begin, zip_end, is_key_null(invalidkey, nullval));
    } else {
      val = ::thrust::count_if(::thrust::device, col->begin(), col->end(), is_null(nullval));
    }
    return {std::make_shared<AnyDataType>(QueryDataType::UINT, val)};
  }
};

}  // namespace

void AggMissingOp::Evaluator::runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                                    const size_t numbytes,
                                    const CudaMappedBuffers::InputInfo& inputinfo,
                                    const QueryDataType columnDataType,
                                    const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                                    const std::shared_ptr<thrust::ThrustVboColumn<int64_t>>& keyCol) {
  ThrustOpEvaluator::runMultiTypeOp<MissingEval>(columnDataType, thrustDataPtr, numbytes, inputinfo, buf, keyCol);
}

/************************ MIN evaluation ************************/
namespace {

// taken from SqlTypesLayout.h exp_to_scale
// TODO(croot): Copying that function here as otherwise #include<SqlTypesLayout.h>
// gets a bunch of compilation warnings that need to be fixed.
// Once those are fixed, we can remove this.
inline double exp_to_scale(const unsigned exp) {
  double res = 1;
  for (unsigned i = 0; i < exp; ++i) {
    res *= 10;
  }
  return res;
}

struct DecimalConverter {
  const double scale;
  DecimalConverter(const unsigned exponent) : scale(exp_to_scale(exponent)) {}
  __host__ __device__ double operator()(const int64_t& val) const { return static_cast<double>(val) / scale; }
};

template <typename T, int numElems = 1>
struct MinimumEval {
  struct nullCompare {
    const T _nullval;
    nullCompare(const T nullval) : _nullval(nullval) {}
    __host__ __device__ bool operator()(const T& v1, const T& v2) const {
      if (v2 == _nullval) {
        return true;
      } else if (v1 == _nullval) {
        return false;
      }
      return v1 < v2;
    }
  };

  struct tupleCompare : public nullCompare {
    const int64_t _invalidkey;

    tupleCompare(const int64_t invalidkey, const T nullval) : nullCompare(nullval), _invalidkey(invalidkey) {}

    __host__ __device__ bool operator()(const ::thrust::tuple<T, int64_t>& a,
                                        const ::thrust::tuple<T, int64_t>& b) const {
      if (::thrust::get<1>(b) == _invalidkey) {
        return true;
      } else if (::thrust::get<1>(a) == _invalidkey) {
        return false;
      }
      return nullCompare::operator()(::thrust::get<0>(a), ::thrust::get<0>(b));
    }
  };

  static AggDataList getReturnVal(const SQLTypeInfo& type_info, const T& val) {
    return {std::make_shared<AnyDataType>(TypeToQueryDataTypeSelector<T>::getQueryDataType(), val)};
  }

  static AggDataList eval(const int64_t invalidkey,
                          const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                          const size_t numbytes,
                          const CudaMappedBuffers::InputInfo& inputinfo,
                          const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                          const std::shared_ptr<thrust::ThrustVboColumn<int64_t>>& keyCol) {
    T val(0);
    auto col =
        thrust::getThrustVboColumn<T, numElems>(thrustDataPtr, numbytes, inputinfo.attrName, inputinfo.dataLayout);
    const auto nullval = getNullValue<T>(inputinfo.typeInfo);
    if (keyCol) {
      auto zip_begin = ::thrust::make_zip_iterator(::thrust::make_tuple(col->begin(), keyCol->begin()));
      auto zip_end = ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), keyCol->end()));
      auto minelem = ::thrust::min_element(::thrust::device, zip_begin, zip_end, tupleCompare(invalidkey, nullval));
      val = ::thrust::get<0>(*minelem);
    } else {
      auto minelem = ::thrust::min_element(::thrust::device, col->begin(), col->end(), nullCompare(nullval));
      val = *minelem;
    }
    return getReturnVal(inputinfo.typeInfo, val);
  }
};

template <>
AggDataList MinimumEval<int64_t>::getReturnVal(const SQLTypeInfo& type_info, const int64_t& val) {
  if (type_info.is_decimal()) {
    DecimalConverter conv(type_info.get_scale());
    return {std::make_shared<AnyDataType>(QueryDataType::DOUBLE, conv(val))};
  }
  return {std::make_shared<AnyDataType>(TypeToQueryDataTypeSelector<int64_t>::getQueryDataType(), val)};
}

}  // namespace

void AggMinOp::Evaluator::runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                                const size_t numbytes,
                                const CudaMappedBuffers::InputInfo& inputinfo,
                                const QueryDataType columnDataType,
                                const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                                const std::shared_ptr<thrust::ThrustVboColumn<int64_t>>& keyCol) {
  ThrustOpEvaluator::runMultiTypeOp<MinimumEval>(columnDataType, thrustDataPtr, numbytes, inputinfo, buf, keyCol);
}

/************************ MAX evaluation ************************/
namespace {
template <typename T, int numElems = 1>
struct MaximumEval {
  struct nullCompare {
    const T _nullval;
    nullCompare(const T nullval) : _nullval(nullval) {}
    __host__ __device__ bool operator()(const T& v1, const T& v2) const {
      if (v2 == _nullval) {
        return false;
      } else if (v1 == _nullval) {
        return true;
      }
      return v1 < v2;
    }
  };

  struct tupleCompare : nullCompare {
    const int64_t _invalidkey;

    tupleCompare(const int64_t invalidkey, const T nullval) : nullCompare(nullval), _invalidkey(invalidkey) {}

    __host__ __device__ bool operator()(const ::thrust::tuple<T, int64_t>& a,
                                        const ::thrust::tuple<T, int64_t>& b) const {
      if (::thrust::get<1>(b) == _invalidkey) {
        return false;
      } else if (::thrust::get<1>(a) == _invalidkey) {
        return true;
      }
      return nullCompare::operator()(::thrust::get<0>(a), ::thrust::get<0>(b));
    }
  };

  static AggDataList getReturnVal(const SQLTypeInfo& type_info, const T& val) {
    return {std::make_shared<AnyDataType>(TypeToQueryDataTypeSelector<T>::getQueryDataType(), val)};
  }

  static AggDataList eval(const int64_t invalidkey,
                          const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                          const size_t numbytes,
                          const CudaMappedBuffers::InputInfo& inputinfo,
                          const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                          const std::shared_ptr<thrust::ThrustVboColumn<int64_t>>& keyCol) {
    T val(0);
    auto col =
        thrust::getThrustVboColumn<T, numElems>(thrustDataPtr, numbytes, inputinfo.attrName, inputinfo.dataLayout);
    const auto nullval = getNullValue<T>(inputinfo.typeInfo);
    if (keyCol) {
      auto zip_begin = ::thrust::make_zip_iterator(::thrust::make_tuple(col->begin(), keyCol->begin()));
      auto zip_end = ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), keyCol->end()));
      auto maxelem = ::thrust::max_element(::thrust::device, zip_begin, zip_end, tupleCompare(invalidkey, nullval));
      val = ::thrust::get<0>(*maxelem);
    } else {
      auto maxelem = ::thrust::max_element(::thrust::device, col->begin(), col->end(), nullCompare(nullval));
      val = *maxelem;
    }
    return getReturnVal(inputinfo.typeInfo, val);
  }
};

template <>
AggDataList MaximumEval<int64_t>::getReturnVal(const SQLTypeInfo& type_info, const int64_t& val) {
  if (type_info.is_decimal()) {
    DecimalConverter conv(type_info.get_scale());
    return {std::make_shared<AnyDataType>(QueryDataType::DOUBLE, conv(val))};
  }
  return {std::make_shared<AnyDataType>(TypeToQueryDataTypeSelector<int64_t>::getQueryDataType(), val)};
}
}  // namespace

void AggMaxOp::Evaluator::runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                                const size_t numbytes,
                                const CudaMappedBuffers::InputInfo& inputinfo,
                                const QueryDataType columnDataType,
                                const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                                const std::shared_ptr<thrust::ThrustVboColumn<int64_t>>& keyCol) {
  ThrustOpEvaluator::runMultiTypeOp<MaximumEval>(columnDataType, thrustDataPtr, numbytes, inputinfo, buf, keyCol);
}

/*********************** SUM evaluation ***********************/
namespace {
template <typename T, int numElems = 1>
struct SumEval {
  struct nullTransform {
    const T _nullval;
    nullTransform(const T nullval) : _nullval(nullval) {}
    __host__ __device__ T operator()(const T& v) const {
      if (v == _nullval) {
        return T(0);
      }
      return v;
    }
  };
  struct keySum : public nullTransform {
    const int64_t _invalidkey;

    keySum(const int64_t invalidkey, const T nullval) : nullTransform(nullval), _invalidkey(invalidkey) {}

    __host__ __device__ T operator()(const ::thrust::tuple<T, int64_t>& val) const {
      if (::thrust::get<1>(val) == _invalidkey) {
        return T(0);
      }
      return nullTransform::operator()(::thrust::get<0>(val));
    }
  };

  static AggDataList getReturnVal(const SQLTypeInfo& type_info, const T& val) {
    return {std::make_shared<AnyDataType>(TypeToQueryDataTypeSelector<T>::getQueryDataType(), val)};
  }

  static AggDataList eval(const int64_t invalidkey,
                          const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                          const size_t numbytes,
                          const CudaMappedBuffers::InputInfo& inputinfo,
                          const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                          const std::shared_ptr<thrust::ThrustVboColumn<int64_t>>& keyCol) {
    T val(0);
    auto col =
        thrust::getThrustVboColumn<T, numElems>(thrustDataPtr, numbytes, inputinfo.attrName, inputinfo.dataLayout);
    const auto nullval = getNullValue<T>(inputinfo.typeInfo);

    // TODO(croot): handle overflow
    if (keyCol) {
      auto zip_begin = ::thrust::make_zip_iterator(::thrust::make_tuple(col->begin(), keyCol->begin()));
      auto zip_end = ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), keyCol->end()));
      val = ::thrust::transform_reduce(
          ::thrust::device, zip_begin, zip_end, keySum(invalidkey, nullval), T(0), ::thrust::plus<T>());
    } else {
      val = ::thrust::transform_reduce(
          ::thrust::device, col->begin(), col->end(), nullTransform(nullval), T(0), ::thrust::plus<T>());
    }
    return getReturnVal(inputinfo.typeInfo, val);
  }
};

template <>
AggDataList SumEval<int64_t>::getReturnVal(const SQLTypeInfo& type_info, const int64_t& val) {
  if (type_info.is_decimal()) {
    DecimalConverter conv(type_info.get_scale());
    return {std::make_shared<AnyDataType>(QueryDataType::DOUBLE, conv(val))};
  }
  return {std::make_shared<AnyDataType>(TypeToQueryDataTypeSelector<int64_t>::getQueryDataType(), val)};
}
}  // namespace

void AggSumOp::Evaluator::runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                                const size_t numbytes,
                                const CudaMappedBuffers::InputInfo& inputinfo,
                                const QueryDataType columnDataType,
                                const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                                const std::shared_ptr<thrust::ThrustVboColumn<int64_t>>& keyCol) {
  ThrustOpEvaluator::runMultiTypeOp<SumEval>(columnDataType, thrustDataPtr, numbytes, inputinfo, buf, keyCol);
}

/******************** SQDIFFSUM evaluation ********************/
namespace {

template <typename T, int numElems = 1>
struct SqDiffSumEval {
  struct isNull {
    const T _nullval;
    isNull(const T nullval) : _nullval(nullval) {}
    __host__ __device__ bool operator()(const T& v) const {
      if (v == _nullval) {
        return true;
      }
      return false;
    }
  };

  // squarediff<T> computes the squared difference from a value
  template <typename FType>
  struct squarediff : public isNull {
    FType _val;
    squarediff(const FType& val, const T nullval) : isNull(nullval), _val(val) {}

    __host__ __device__ FType operator()(const T& x) const {
      if (isNull::operator()(x)) {
        return FType(0);
      }
      auto diff = static_cast<FType>(x) - _val;
      return diff * diff;
    }
  };

  template <typename FType>
  struct keysquareddiff : public squarediff<FType> {
    const int64_t _invalidkey;

    keysquareddiff(const int64_t invalidkey, const FType& val, const T nullval)
        : squarediff<FType>(val, nullval), _invalidkey(invalidkey) {}

    __host__ __device__ FType operator()(const ::thrust::tuple<T, int64_t>& val) const {
      if (::thrust::get<1>(val) == _invalidkey) {
        return FType(0);
      }

      return squarediff<FType>::operator()(::thrust::get<0>(val));
    }
  };

  static AggDataList eval(const int64_t invalidkey,
                          const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                          const size_t numbytes,
                          const CudaMappedBuffers::InputInfo& inputinfo,
                          const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                          const std::shared_ptr<thrust::ThrustVboColumn<int64_t>>& keyCol,
                          const AnyDataType& mean) {
    using OutType = typename FloatingPtTypeSelector<T>::type;
    OutType val(0);
    auto col =
        thrust::getThrustVboColumn<T, numElems>(thrustDataPtr, numbytes, inputinfo.attrName, inputinfo.dataLayout);
    const auto nullval = getNullValue<T>(inputinfo.typeInfo);
    if (keyCol) {
      auto zip_begin = ::thrust::make_zip_iterator(::thrust::make_tuple(col->begin(), keyCol->begin()));
      auto zip_end = ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), keyCol->end()));
      val = ::thrust::transform_reduce(zip_begin,
                                       zip_end,
                                       keysquareddiff<OutType>(invalidkey, mean.getVal<OutType>(), nullval),
                                       OutType(0),
                                       ::thrust::plus<OutType>());
    } else {
      val = ::thrust::transform_reduce(col->begin(),
                                       col->end(),
                                       squarediff<OutType>(mean.getVal<OutType>(), nullval),
                                       OutType(0),
                                       ::thrust::plus<OutType>());
    }
    return {std::make_shared<AnyDataType>(TypeToQueryDataTypeSelector<OutType>::getQueryDataType(), val)};
  }
};

template <>
struct SqDiffSumEval<int64_t> {
  struct isNull {
    const int64_t _nullval;
    isNull(const int64_t nullval) : _nullval(nullval) {}
    __host__ __device__ bool operator()(const int64_t& v) const {
      if (v == _nullval) {
        return true;
      }
      return false;
    }
  };

  // squarediff<int64_t> computes the squared difference from a value
  struct squarediff : public isNull {
    double _val;
    DecimalConverter conv;
    const bool conv_decimal;
    squarediff(const double val, const SQLTypeInfo& type_info)
        : isNull(getNullValue<int64_t>(type_info)),
          _val(val),
          conv(type_info.get_scale()),
          conv_decimal(type_info.is_decimal()) {}

    __host__ __device__ double operator()(const int64_t& x) const {
      if (isNull::operator()(x)) {
        return double(0);
      }
      auto diff = (conv_decimal ? conv(x) : static_cast<double>(x)) - _val;
      return diff * diff;
    }
  };

  struct keysquareddiff : public squarediff {
    const int64_t _invalidkey;

    keysquareddiff(const int64_t invalidkey, const double& val, const SQLTypeInfo& type_info)
        : squarediff(val, type_info), _invalidkey(invalidkey) {}

    __host__ __device__ double operator()(const ::thrust::tuple<int64_t, int64_t>& val) const {
      if (::thrust::get<1>(val) == _invalidkey) {
        return double(0);
      }

      return squarediff::operator()(::thrust::get<0>(val));
    }
  };

  static AggDataList eval(const int64_t invalidkey,
                          const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                          const size_t numbytes,
                          const CudaMappedBuffers::InputInfo& inputinfo,
                          const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                          const std::shared_ptr<thrust::ThrustVboColumn<int64_t>>& keyCol,
                          const AnyDataType& mean) {
    double val(0);
    auto col = thrust::getThrustVboColumn<int64_t>(thrustDataPtr, numbytes, inputinfo.attrName, inputinfo.dataLayout);
    if (keyCol) {
      auto zip_begin = ::thrust::make_zip_iterator(::thrust::make_tuple(col->begin(), keyCol->begin()));
      auto zip_end = ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), keyCol->end()));
      val = ::thrust::transform_reduce(zip_begin,
                                       zip_end,
                                       keysquareddiff(invalidkey, mean.getVal<double>(), inputinfo.typeInfo),
                                       double(0),
                                       ::thrust::plus<double>());
    } else {
      val = ::thrust::transform_reduce(col->begin(),
                                       col->end(),
                                       squarediff(mean.getVal<double>(), inputinfo.typeInfo),
                                       double(0),
                                       ::thrust::plus<double>());
    }
    return {std::make_shared<AnyDataType>(QueryDataType::DOUBLE, val)};
  }
};

}  // namespace

void AggSqDiffSumOp::Evaluator::runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                                      const size_t numbytes,
                                      const CudaMappedBuffers::InputInfo& inputinfo,
                                      const QueryDataType columnDataType,
                                      const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                                      const std::shared_ptr<thrust::ThrustVboColumn<int64_t>>& keyCol) {
  CHECK(avg_result_);
  ThrustOpEvaluator::runMultiTypeOp<SqDiffSumEval>(
      columnDataType, thrustDataPtr, numbytes, inputinfo, buf, keyCol, *avg_result_);
}

/********************* DISTINCT evaluation *********************/
namespace {
template <typename T, int numElems = 1>
struct DistinctEval {
  static AggDataList getReturnVal(const SQLTypeInfo& type_info,
                                  ::thrust::device_vector<T>& distinctvec,
                                  const size_t numresults) {
    std::vector<T> h_results(numresults);

    // NOTE: cuMemcpy is much faster than thrust copy routines such as std::vector<T>(resultvec.begin(), newends.first))
    // This is likely because the std::vector copy does an iteration through the iterators.
    // A direct memcpy is much, much faster.
    cuMemcpyDtoH(&h_results[0], (CUdeviceptr)::thrust::raw_pointer_cast(distinctvec.data()), numresults * sizeof(T));
    return {std::make_shared<AnyDataType>(std::move(h_results))};
  }

  static AggDataList eval(const int64_t invalidkey,
                          const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                          const size_t numbytes,
                          const CudaMappedBuffers::InputInfo& inputinfo,
                          const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                          const std::shared_ptr<thrust::ThrustVboColumn<int64_t>>& keyCol) {
    // NOTE; not using count as a dependency here because we need the individual counts
    // per gpu. If we grabbed the count as a dependency we'd get the total of all
    // the entire distributed set.
    uint32_t numitems = 0;
    if (keyCol) {
      numitems = ::thrust::count_if(::thrust::device, keyCol->begin(), keyCol->end(), is_valid(invalidkey));
    } else {
      numitems = buf->numItems(inputinfo.dataLayout);
    }

    if (!numitems) {
      return {std::make_shared<AnyDataType>(std::vector<T>())};
    }

    // TODO(croot): use data mgr to allocate these extra arrays
    ::thrust::device_vector<T> distinctvec(numitems);
    auto col =
        thrust::getThrustVboColumn<T, numElems>(thrustDataPtr, numbytes, inputinfo.attrName, inputinfo.dataLayout);
    if (keyCol) {
      ::thrust::copy_if(
          ::thrust::device, col->begin(), col->end(), keyCol->begin(), distinctvec.begin(), is_valid(invalidkey));
    } else {
      ::thrust::copy(::thrust::device, col->begin(), col->end(), distinctvec.begin());
    }

    ::thrust::sort(::thrust::device, distinctvec.begin(), distinctvec.end());
    auto newend = ::thrust::unique(::thrust::device, distinctvec.begin(), distinctvec.end());

    const auto numresults = newend - distinctvec.begin();
    return getReturnVal(inputinfo.typeInfo, distinctvec, numresults);
  }
};

template <>
AggDataList DistinctEval<int64_t>::getReturnVal(const SQLTypeInfo& type_info,
                                                ::thrust::device_vector<int64_t>& distinctvec,
                                                const size_t numresults) {
  std::vector<int64_t> h_results(numresults);

  // NOTE: cuMemcpy is much faster than thrust copy routines such as std::vector<T>(resultvec.begin(), newends.first))
  // This is likely because the std::vector copy does an iteration through the iterators.
  // A direct memcpy is much, much faster.
  cuMemcpyDtoH(
      &h_results[0], (CUdeviceptr)::thrust::raw_pointer_cast(distinctvec.data()), numresults * sizeof(int64_t));
  if (type_info.is_decimal()) {
    DecimalConverter conv(type_info.get_scale());
    std::vector<double> conv_h_results(numresults);
    // TODO(croot): multi-thread this conversion or use thrust, or do one or the other depending on available memory?
    // Right now I'm making the assumption that the cardinality of a decimal column will be small, in which case
    // this conversion will be quick.
    std::transform(
        h_results.begin(), h_results.end(), conv_h_results.begin(), [&conv](const int64_t v) { return conv(v); });
    return {std::make_shared<AnyDataType>(std::move(conv_h_results))};
  }
  return {std::make_shared<AnyDataType>(std::move(h_results))};
}
}  // namespace

void AggDistinctOp::Evaluator::runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                                     const size_t numbytes,
                                     const CudaMappedBuffers::InputInfo& inputinfo,
                                     const QueryDataType columnDataType,
                                     const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                                     const std::shared_ptr<thrust::ThrustVboColumn<int64_t>>& keyCol) {
  ThrustOpEvaluator::runMultiTypeOp<DistinctEval>(columnDataType, thrustDataPtr, numbytes, inputinfo, buf, keyCol);
}

/*************** DISTINCT_HISTOGRAM evaluation *****************/
namespace {
template <typename T, int numElems = 1>
struct DistinctHistogramEval {
  static AggDataList getReturnVal(const SQLTypeInfo& type_info,
                                  ::thrust::device_vector<T>& resultvec,
                                  ::thrust::device_vector<uint32_t>& resultcntvec,
                                  const size_t numresults) {
    // TODO(croot): use data mgr to allocate these extra arrays
    std::vector<T> h_results(numresults);
    std::vector<uint32_t> h_resultscnt(numresults);

    // NOTE: cuMemcpy is much faster than thrust copy routines such as std::vector<T>(resultvec.begin(), newends.first))
    // This is likely because the std::vector copy does an iteration through the iterators.
    // A direct memcpy is much, much faster.
    cuMemcpyDtoH(&h_results[0], (CUdeviceptr)::thrust::raw_pointer_cast(resultvec.data()), numresults * sizeof(T));
    cuMemcpyDtoH(
        &h_resultscnt[0], (CUdeviceptr)::thrust::raw_pointer_cast(resultcntvec.data()), numresults * sizeof(uint32_t));

    return {std::make_shared<AnyDataType>(std::move(h_results)),
            std::make_shared<AnyDataType>(std::move(h_resultscnt))};
  }

  static AggDataList eval(const int64_t invalidkey,
                          const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                          const size_t numbytes,
                          const CudaMappedBuffers::InputInfo& inputinfo,
                          const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                          const std::shared_ptr<thrust::ThrustVboColumn<int64_t>>& keyCol) {
    // NOTE; not using count as a dependency here because we need the individual counts
    // per gpu. If we grabbed the count as a dependency we'd get the total of all
    // the entire distributed set.
    uint32_t numitems = 0;
    if (keyCol) {
      numitems = ::thrust::count_if(::thrust::device, keyCol->begin(), keyCol->end(), is_valid(invalidkey));
    } else {
      numitems = buf->numItems(inputinfo.dataLayout);
    }

    if (!numitems) {
      return {std::make_shared<AnyDataType>(std::vector<T>()), std::make_shared<AnyDataType>(std::vector<uint32_t>())};
    }

    //
    // The following is an example of what the data looks like after each step
    // of building the histogram.
    //
    // Let's start with this example:
    // distinctvec =    [ 1, 5, 3, 10, 8, 5, 10, 6, 7, 3, 1, 1]
    //
    // Ater sorting:
    // distinctvec =    [ 1, 1, 1, 3, 3, 5, 5, 6, 7, 8, 10, 10]
    //
    // After reduce by key: // uses a const iterator (which means all 1 values)
    // resultvec =    [ 1, 3, 5, 6, 7, 8, 10]
    // resultcntvec = [ 3, 2, 2, 1, 1, 1,  2]
    //

    // TODO(croot): use data mgr to allocate these extra arrays
    ::thrust::device_vector<T> distinctvec(numitems);

    auto col =
        thrust::getThrustVboColumn<T, numElems>(thrustDataPtr, numbytes, inputinfo.attrName, inputinfo.dataLayout);
    if (keyCol) {
      ::thrust::copy_if(
          ::thrust::device, col->begin(), col->end(), keyCol->begin(), distinctvec.begin(), is_valid(invalidkey));
    } else {
      ::thrust::copy(::thrust::device, col->begin(), col->end(), distinctvec.begin());
    }

    ::thrust::sort(::thrust::device, distinctvec.begin(), distinctvec.end());

    // TODO(croot): doing the unique below to determine number of unique
    // values so we know how big the resulting cnt vector should be.
    // Is there a better way to do this? We just need some kind of "count_if"
    // that scans and increments if the previous value is different than the current.
    // Does thrust have such a thing? This is the best way I could find at the time
    // which means we could be wasting space if numitems is a lot bigger than numunique
    ::thrust::device_vector<T> resultvec(numitems);
    auto uniqueend = ::thrust::unique_copy(::thrust::device, distinctvec.begin(), distinctvec.end(), resultvec.begin());
    ::thrust::device_vector<uint32_t> resultcntvec(uniqueend - resultvec.begin());

    auto newends = ::thrust::reduce_by_key(::thrust::device,
                                           distinctvec.begin(),
                                           distinctvec.end(),
                                           ::thrust::make_constant_iterator(1),
                                           resultvec.begin(),
                                           resultcntvec.begin());

    auto numresults = newends.first - resultvec.begin();
    return getReturnVal(inputinfo.typeInfo, resultvec, resultcntvec, numresults);
  }
};

template <>
AggDataList DistinctHistogramEval<int64_t>::getReturnVal(const SQLTypeInfo& type_info,
                                                         ::thrust::device_vector<int64_t>& resultvec,
                                                         ::thrust::device_vector<uint32_t>& resultcntvec,
                                                         const size_t numresults) {
  // TODO(croot): use data mgr to allocate these extra arrays
  std::vector<int64_t> h_results(numresults);
  std::vector<uint32_t> h_resultscnt(numresults);

  // NOTE: cuMemcpy is much faster than thrust copy routines such as std::vector<T>(resultvec.begin(), newends.first))
  // This is likely because the std::vector copy does an iteration through the iterators.
  // A direct memcpy is much, much faster.
  cuMemcpyDtoH(&h_results[0], (CUdeviceptr)::thrust::raw_pointer_cast(resultvec.data()), numresults * sizeof(int64_t));
  cuMemcpyDtoH(
      &h_resultscnt[0], (CUdeviceptr)::thrust::raw_pointer_cast(resultcntvec.data()), numresults * sizeof(uint32_t));

  if (type_info.is_decimal()) {
    DecimalConverter conv(type_info.get_scale());
    std::vector<double> conv_h_results(numresults);
    // TODO(croot): multi-thread this conversion or use thrust, or do one or the other depending on available memory?
    // Right now I'm making the assumption that the cardinality of a decimal column will be small, in which case
    // this conversion will be quick.
    std::transform(
        h_results.begin(), h_results.end(), conv_h_results.begin(), [&conv](const int64_t v) { return conv(v); });
    return {std::make_shared<AnyDataType>(std::move(conv_h_results)),
            std::make_shared<AnyDataType>(std::move(h_resultscnt))};
  }

  return {std::make_shared<AnyDataType>(std::move(h_results)), std::make_shared<AnyDataType>(std::move(h_resultscnt))};
}
}  // namespace

void AggDistinctHistogramOp::Evaluator::runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                                              const size_t numbytes,
                                              const CudaMappedBuffers::InputInfo& inputinfo,
                                              const QueryDataType columnDataType,
                                              const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                                              const std::shared_ptr<thrust::ThrustVboColumn<int64_t>>& keyCol) {
  ThrustOpEvaluator::runMultiTypeOp<DistinctHistogramEval>(
      columnDataType, thrustDataPtr, numbytes, inputinfo, buf, keyCol);
}

/******************** QUANTILE evaluation **********************/
namespace {

template <typename T, typename TT>
void findQuantiles(std::vector<T>& quantiles,
                   const AggQuantileOp::Props& props,
                   const std::vector<T>& vals,
                   const ::thrust::device_vector<T>& thrust_vals,
                   const AnyDataType& distinct_cnts) {
  const auto& cnts = distinct_cnts.getVectorRef<TT>();
  ::thrust::device_vector<TT> thrust_cnts(distinct_cnts.size());
  cuMemcpyHtoD((CUdeviceptr)::thrust::raw_pointer_cast(thrust_cnts.data()), &cnts[0], cnts.size() * sizeof(TT));
  ::thrust::inclusive_scan(::thrust::device, thrust_cnts.begin(), thrust_cnts.end(), thrust_cnts.begin());
  const uint32_t population_size = thrust_cnts[thrust_cnts.size() - 1];
  if (population_size == 1) {
    quantiles.resize(quantiles.size() + props.num_quantiles - 1, vals[0]);
  } else {
    const auto population_size_d = static_cast<double>(population_size);
    const double quantile_diff = (population_size_d - 1) / std::max(static_cast<double>(props.num_quantiles), 1.0);
    double curr_quantile = quantile_diff;
    for (size_t i = 0; i < props.num_quantiles - 1; ++i, curr_quantile += quantile_diff) {
      const auto quantile_idx = static_cast<TT>(std::ceil(curr_quantile));
      const auto range = ::thrust::equal_range(::thrust::device, thrust_cnts.begin(), thrust_cnts.end(), quantile_idx);
      const auto idx1 = range.first - thrust_cnts.begin();
      const auto value0 = vals[idx1];
      if (range.first != range.second) {
        CHECK(range.second != thrust_cnts.end());
        const auto value1 = vals[idx1 + 1];
        quantiles.push_back(value0 + (value1 - value0) * (curr_quantile - static_cast<double>(quantile_idx) + 1));
      } else {
        quantiles.push_back(value0);
      }
    }
  }
}

template <typename T, int numElems = 1>
struct QuantileEval {
  static AggDataList eval(const AggQuantileOp::Props& props,
                          const AnyDataType& distinct_vals,
                          const AnyDataType& distinct_cnts) {
    const auto& vals = distinct_vals.getVectorRef<T>();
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

      ::thrust::device_vector<T> thrust_vals(vals.size());
      cuMemcpyHtoD((CUdeviceptr)::thrust::raw_pointer_cast(thrust_vals.data()), &vals[0], vals.size() * sizeof(T));
      if (distinct_cnts.getType() == QueryDataType::UINT) {
        findQuantiles<T, uint32_t>(quantiles, props, vals, thrust_vals, distinct_cnts);
      } else {
        findQuantiles<T, int>(quantiles, props, vals, thrust_vals, distinct_cnts);
      }

      if (props.include_extrema) {
        quantiles.push_back(distinct_vals.getValAtIndex<T>(distinct_vals.size() - 1));
        CHECK_EQ(quantiles.size(), props.num_quantiles + 1);
      } else {
        CHECK_EQ(quantiles.size(), props.num_quantiles - 1);
      }
    }

    return {std::make_shared<AnyDataType>(quantiles)};
  }
};
}  // namespace
void AggQuantileOp::Evaluator::runOpFromHistogramResults(
    const std::vector<std::shared_ptr<AnyDataType>>& distinct_histogram_results) {
  ThrustDepResultOpEvaluator::runMultiTypeOp<QuantileEval>(
      distinct_histogram_results[0]->getType(), props_, *distinct_histogram_results[0], *distinct_histogram_results[1]);
}

/****************** TOPK/BOTTOMK evaluation ********************/
namespace {
template <typename T, int numElems = 1>
struct TopBottomKEval {
  static AggDataList eval(const bool ascending,
                          const uint16_t k,
                          const AnyDataType& distinct_vals,
                          const AnyDataType& distinct_cnts) {
    const auto& vals = distinct_vals.getVectorRef<T>();
    if (vals.size() < k) {
      return {std::make_shared<AnyDataType>(vals)};
    }

    ::thrust::device_vector<T> thrust_vals(vals.size());
    cuMemcpyHtoD((CUdeviceptr)::thrust::raw_pointer_cast(thrust_vals.data()), &vals[0], vals.size() * sizeof(T));
    if (distinct_cnts.getType() == QueryDataType::UINT) {
      const auto& cnts = distinct_cnts.getVectorRef<uint32_t>();
      ::thrust::device_vector<uint32_t> thrust_cnts(distinct_cnts.size());
      cuMemcpyHtoD(
          (CUdeviceptr)::thrust::raw_pointer_cast(thrust_cnts.data()), &cnts[0], cnts.size() * sizeof(uint32_t));
      if (ascending) {
        ::thrust::sort_by_key(
            ::thrust::device, thrust_cnts.begin(), thrust_cnts.end(), thrust_vals.begin(), ::thrust::less<uint32_t>());
      } else {
        ::thrust::sort_by_key(::thrust::device,
                              thrust_cnts.begin(),
                              thrust_cnts.end(),
                              thrust_vals.begin(),
                              ::thrust::greater<uint32_t>());
      }
    } else {
      const auto& cnts = distinct_cnts.getVectorRef<int>();
      ::thrust::device_vector<int> thrust_cnts(distinct_cnts.size());
      cuMemcpyHtoD((CUdeviceptr)::thrust::raw_pointer_cast(thrust_cnts.data()), &cnts[0], cnts.size() * sizeof(int));
      if (ascending) {
        ::thrust::sort_by_key(
            ::thrust::device, thrust_cnts.begin(), thrust_cnts.end(), thrust_vals.begin(), ::thrust::less<int>());
      } else {
        ::thrust::sort_by_key(
            ::thrust::device, thrust_cnts.begin(), thrust_cnts.end(), thrust_vals.begin(), ::thrust::greater<int>());
      }
    }

    std::vector<T> h_results(k);
    cuMemcpyDtoH(&h_results[0], (CUdeviceptr)::thrust::raw_pointer_cast(thrust_vals.data()), k * sizeof(T));
    return {std::make_shared<AnyDataType>(std::move(h_results))};
  }
};
}  // namespace

void AggTopBottomKOp::Evaluator::runOpFromDepResults(const OpEvaluatorShPtr& dep_op) {
  // Note: dep_op should have already been properly validated by the time we get here
  CHECK(dep_op);
  CHECK(dep_op->getOpType() == OpType::DISTINCT_HISTOGRAM);
  const auto& results = dep_op->getResults();
  AggDistinctHistogramOp::Evaluator::validateData(results);
  ThrustDepResultOpEvaluator::runMultiTypeOp<TopBottomKEval>(results[0]->getType(), asc_, k_, *results[0], *results[1]);
}

}  // namespace QueryRenderer
