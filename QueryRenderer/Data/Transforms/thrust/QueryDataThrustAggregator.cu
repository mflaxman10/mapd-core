#include "QueryDataThrustAggregator.h"

#include "../../../Utils/thrust/ThrustGLBufferAttrItr.h"
#include "../../../Utils/NumericUtils.h"

#include <thrust/device_vector.h>
#include <thrust/extrema.h>
#include <thrust/execution_policy.h>
#include <thrust/reduce.h>
#include <thrust/unique.h>

namespace QueryRenderer {
namespace thrust {

void ThrustOpEvaluator::runOp(std::shared_ptr<ThrustOpEvaluator>& op_evaluator,
                              const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                              const size_t numbytes,
                              const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                              const std::shared_ptr<int64_t>& invalidkey,
                              const std::string& columnName,
                              const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout) {
  CHECK(op_evaluator);
  const auto& attrInfo = dataLayout->getAttributeInfo(columnName);
  const auto dataType = convertToQueryDataType(attrInfo.type);
  auto offset = buf->getOffsetBytes(dataLayout);
  auto dataPtr = thrustDataPtr + offset;
  auto bytestouse = buf->getNumUsedBytes(dataLayout);

  std::shared_ptr<ThrustVboColumn<int64_t>> keycol;
  if (invalidkey && dataLayout->hasAttribute("key") &&
      dataLayout->getAttributeType("key") == ::Rendering::GL::Resources::GLBufferAttrType::INT64) {
    keycol = getThrustVboColumn<int64_t>(dataPtr, bytestouse, "key", dataLayout);
  }

  try {
    op_evaluator->runOp(dataPtr, bytestouse, columnName, dataType, buf, dataLayout, keycol);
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

} // namespace

/*********************** COUNT evaluator ***********************/
void ColCount::runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                     const size_t numbytes,
                     const std::string& columnName,
                     const QueryDataType columnDataType,
                     const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                     const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                     const std::shared_ptr<ThrustVboColumn<int64_t>>& keyCol) {
  uint32_t val(0);
  if (keyCol) {
    val = ::thrust::count_if(::thrust::device, keyCol->begin(), keyCol->end(), is_valid(invalid_key_));
  } else {
    val = buf->numItems(dataLayout);
  }
  result_.reset(new AnyDataType(QueryDataType::UINT, val));
}

/*********************** VALID evaluation ***********************/
namespace {
template <typename T, int numElems = 1>
struct ValidEval {

struct is_key_notnull {
  const int64_t _invalidkey;
  const T _nullval;

  is_key_notnull(const int64_t invalidkey, const T nullval) : _invalidkey(invalidkey), _nullval(nullval) {}

      __host__ __device__
  bool operator()(const ::thrust::tuple<T, int64_t>& val) const
  {
    return ::thrust::get<1>(val) != _invalidkey && ::thrust::get<0>(val) != _nullval;
  }
};

struct is_not_null {
  const T _nullval;

  is_not_null(T nullval) : _nullval(nullval) {}

  __host__ __device__ bool operator()(const T& val) { return val != _nullval; }
};

static std::shared_ptr<AnyDataType> eval(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                                         const size_t numbytes,
                                         const std::string& columnName,
                                         const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                                         const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                                         const std::shared_ptr<ThrustVboColumn<int64_t>>& keyCol,
                                         const int64_t invalidkey) {
  uint32_t val(0);
  auto col = getThrustVboColumn<T, numElems>(thrustDataPtr, numbytes, columnName, dataLayout);
  if (keyCol) {
    auto zip_begin = ::thrust::make_zip_iterator(::thrust::make_tuple(col->begin(), keyCol->begin()));
    auto zip_end  = ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), keyCol->end()));
    val = ::thrust::count_if(::thrust::device, zip_begin, zip_end,
                             is_key_notnull(invalidkey, getNullValue<T>()));
  } else {
    val = ::thrust::count_if(::thrust::device, col->begin(), col->end(), is_not_null(getNullValue<T>()));
  }
  return std::make_shared<AnyDataType>(QueryDataType::UINT, val);
}

};

} // namespace

void ColValid::runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                     const size_t numbytes,
                     const std::string& columnName,
                     const QueryDataType columnDataType,
                     const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                     const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                     const std::shared_ptr<ThrustVboColumn<int64_t>>& keyCol) {
  ThrustOpEvaluator::runMultiTypeOp<ValidEval>(thrustDataPtr, numbytes, columnName, columnDataType, buf, dataLayout, keyCol);
}

/********************** MISSING evaluation **********************/
namespace {

template <typename T, int numElems = 1>
struct MissingEval {

struct is_key_null {
  const int64_t _invalidkey;
  const T _nullval;

  is_key_null(const int64_t invalidkey, const T nullval) : _invalidkey(invalidkey), _nullval(nullval) {}

      __host__ __device__
  bool operator()(const ::thrust::tuple<T, int64_t>& val) const
  {
    return ::thrust::get<1>(val) != _invalidkey && ::thrust::get<0>(val) == _nullval;
  }
};

struct is_null {
  const T _nullval;

  is_null(T nullval) : _nullval(nullval) {}

  __host__ __device__ bool operator()(const T& val) { return val == _nullval; }
};

static std::shared_ptr<AnyDataType> eval(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                                         const size_t numbytes,
                                         const std::string& columnName,
                                         const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                                         const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                                         const std::shared_ptr<ThrustVboColumn<int64_t>>& keyCol,
                                         const int64_t invalidkey) {
  uint32_t val(0);
  auto col = getThrustVboColumn<T, numElems>(thrustDataPtr, numbytes, columnName, dataLayout);
  if (keyCol) {
    auto zip_begin = ::thrust::make_zip_iterator(::thrust::make_tuple(col->begin(), keyCol->begin()));
    auto zip_end  = ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), keyCol->end()));
    val = ::thrust::count_if(::thrust::device, zip_begin, zip_end,
                             is_key_null(invalidkey, getNullValue<T>()));
  } else {
    val = ::thrust::count_if(::thrust::device, col->begin(), col->end(), is_null(getNullValue<T>()));
  }
  return std::make_shared<AnyDataType>(QueryDataType::UINT, val);
}

};

} // namespace

void ColMissing::runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                       const size_t numbytes,
                       const std::string& columnName,
                       const QueryDataType columnDataType,
                       const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                       const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                       const std::shared_ptr<ThrustVboColumn<int64_t>>& keyCol) {
  ThrustOpEvaluator::runMultiTypeOp<MissingEval>(thrustDataPtr, numbytes, columnName, columnDataType, buf, dataLayout, keyCol);
}

/************************ MIN evaluation ************************/
namespace {
template <typename T, int numElems = 1>
struct MinimumEval {
  struct tupleCompare
  {
    const int64_t _invalidkey;

    tupleCompare(const int64_t invalidkey) : _invalidkey(invalidkey) {}

    __host__ __device__ bool operator()(const ::thrust::tuple<T, int64_t>& a,
                                        const ::thrust::tuple<T, int64_t>& b) const {
      if (::thrust::get<1>(b) == _invalidkey) {
        return true;
      } else if (::thrust::get<1>(a) == _invalidkey) {
        return false;
      } else {
        return ::thrust::get<0>(a) < ::thrust::get<0>(b);
      }
    }
  };

  static std::shared_ptr<AnyDataType> eval(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                                           const size_t numbytes,
                                           const std::string& columnName,
                                           const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                                           const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                                           const std::shared_ptr<ThrustVboColumn<int64_t>>& keyCol,
                                           const int64_t invalidkey) {
    T val(0);
    auto col = getThrustVboColumn<T, numElems>(thrustDataPtr, numbytes, columnName, dataLayout);
    if (keyCol) {
      auto zip_begin = ::thrust::make_zip_iterator(::thrust::make_tuple(col->begin(), keyCol->begin()));
      auto zip_end  = ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), keyCol->end()));
      auto minelem = ::thrust::min_element(::thrust::device, zip_begin, zip_end, tupleCompare(invalidkey));
      val = ::thrust::get<0>(*minelem);
    } else {
      auto minelem = ::thrust::min_element(::thrust::device, col->begin(), col->end());
      val = *minelem;
    }
    return std::make_shared<AnyDataType>(TypeToQueryDataTypeSelector<T>::getQueryDataType(), val);
  }
};
} // namespace

void ColMin::runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                   const size_t numbytes,
                   const std::string& columnName,
                   const QueryDataType columnDataType,
                   const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                   const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                   const std::shared_ptr<ThrustVboColumn<int64_t>>& keyCol) {
  ThrustOpEvaluator::runMultiTypeOp<MinimumEval>(thrustDataPtr, numbytes, columnName, columnDataType, buf, dataLayout, keyCol);
}

/************************ MAX evaluation ************************/
namespace {
template <typename T, int numElems = 1>
struct MaximumEval {
  struct tupleCompare
  {
    const int64_t _invalidkey;

    tupleCompare(const int64_t invalidkey) : _invalidkey(invalidkey) {}

    __host__ __device__ bool operator()(const ::thrust::tuple<T, int64_t>& a,
                                        const ::thrust::tuple<T, int64_t>& b) const {
      if (::thrust::get<1>(b) == _invalidkey) {
        return false;
      } else if (::thrust::get<1>(a) == _invalidkey) {
        return true;
      } else {
        return ::thrust::get<0>(a) < ::thrust::get<0>(b);
      }
    }
  };

  static std::shared_ptr<AnyDataType> eval(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                                           const size_t numbytes,
                                           const std::string& columnName,
                                           const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                                           const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                                           const std::shared_ptr<ThrustVboColumn<int64_t>>& keyCol,
                                           const int64_t invalidkey) {
    T val(0);
    auto col = getThrustVboColumn<T, numElems>(thrustDataPtr, numbytes, columnName, dataLayout);
    if (keyCol) {
      auto zip_begin = ::thrust::make_zip_iterator(::thrust::make_tuple(col->begin(), keyCol->begin()));
      auto zip_end  = ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), keyCol->end()));
      auto maxelem = ::thrust::max_element(::thrust::device, zip_begin, zip_end, tupleCompare(invalidkey));
      val = ::thrust::get<0>(*maxelem);
    } else {
      auto maxelem = ::thrust::max_element(::thrust::device, col->begin(), col->end());
      val = *maxelem;
    }
    return std::make_shared<AnyDataType>(TypeToQueryDataTypeSelector<T>::getQueryDataType(), val);
  }
};
} // namespace

void ColMax::runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                   const size_t numbytes,
                   const std::string& columnName,
                   const QueryDataType columnDataType,
                   const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                   const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                   const std::shared_ptr<ThrustVboColumn<int64_t>>& keyCol) {
  ThrustOpEvaluator::runMultiTypeOp<MaximumEval>(thrustDataPtr, numbytes, columnName, columnDataType, buf, dataLayout, keyCol);
}

/*********************** SUM evaluation ***********************/
namespace {
template <typename T, int numElems = 1>
struct SumEval {
  struct keySum
  {
    const int64_t _invalidkey;

    keySum(const int64_t invalidkey) : _invalidkey(invalidkey) {}

    __host__ __device__ T operator()(const ::thrust::tuple<T, int64_t>& val) const {
      if (::thrust::get<1>(val) == _invalidkey) {
        return T(0);
      }
      return ::thrust::get<0>(val);
    }
  };

  static std::shared_ptr<AnyDataType> eval(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                                           const size_t numbytes,
                                           const std::string& columnName,
                                           const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                                           const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                                           const std::shared_ptr<ThrustVboColumn<int64_t>>& keyCol,
                                           const int64_t invalidkey) {
    T val(0);
    auto col = getThrustVboColumn<T, numElems>(thrustDataPtr, numbytes, columnName, dataLayout);

    // TODO(croot): handle overflow
    if (keyCol) {
      auto zip_begin = ::thrust::make_zip_iterator(::thrust::make_tuple(col->begin(), keyCol->begin()));
      auto zip_end  = ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), keyCol->end()));
      val = ::thrust::transform_reduce(zip_begin, zip_end, keySum(invalidkey), T(0), ::thrust::plus<T>());
    } else {
      val = ::thrust::reduce(::thrust::device, col->begin(), col->end(), T(0), ::thrust::plus<T>());
    }
    return std::make_shared<AnyDataType>(TypeToQueryDataTypeSelector<T>::getQueryDataType(), val);
  }
};
} // namespace

void ColSum::runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                   const size_t numbytes,
                   const std::string& columnName,
                   const QueryDataType columnDataType,
                   const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                   const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                   const std::shared_ptr<ThrustVboColumn<int64_t>>& keyCol) {
  ThrustOpEvaluator::runMultiTypeOp<SumEval>(thrustDataPtr, numbytes, columnName, columnDataType, buf, dataLayout, keyCol);
}

/******************** SQDIFFSUM evaluation ********************/
namespace {
template <typename T, int numElems = 1>
struct SqDiffSumEval {

  template <typename FType>
  struct keysquareddiff
  {
    const int64_t _invalidkey;
    FType _val;

    keysquareddiff(const int64_t invalidkey, const FType& val) : _invalidkey(invalidkey), _val(val) {}

    __host__ __device__
    FType operator()(const ::thrust::tuple<T, int64_t>& val) const
    {
      if (::thrust::get<1>(val) == _invalidkey) {
        return FType(0);
      }

      auto numval = ::thrust::get<0>(val);
      auto diff = static_cast<FType>(numval) - _val;
      return diff * diff;
    }
  };

  // squarediff<T> computes the squared difference from a value
  template <typename FType>
  struct squarediff {
    FType _val;
    squarediff(const FType& val) : _val(val) {}

    __host__ __device__ FType operator()(const T& x) const {
      auto diff = static_cast<FType>(x) - _val;
      return diff * diff;
    }
  };

  static std::shared_ptr<AnyDataType> eval(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                                           const size_t numbytes,
                                           const std::string& columnName,
                                           const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                                           const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                                           const std::shared_ptr<ThrustVboColumn<int64_t>>& keyCol,
                                           const int64_t invalidkey,
                                           const AnyDataType& mean) {
    using OutType = typename FloatingPtTypeSelector<T>::type;
    OutType val(0);
    auto col = getThrustVboColumn<T, numElems>(thrustDataPtr, numbytes, columnName, dataLayout);
    if (keyCol) {
      auto zip_begin = ::thrust::make_zip_iterator(::thrust::make_tuple(col->begin(), keyCol->begin()));
      auto zip_end  = ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), keyCol->end()));
      val = ::thrust::transform_reduce(
              zip_begin,
              zip_end,
              keysquareddiff<OutType>(invalidkey, mean.getVal<OutType>()),
              OutType(0),
              ::thrust::plus<OutType>());
    } else {
      val = ::thrust::transform_reduce(
              col->begin(),
              col->end(),
              squarediff<OutType>(mean.getVal<OutType>()),
              OutType(0),
              ::thrust::plus<OutType>());
    }
    return std::make_shared<AnyDataType>(TypeToQueryDataTypeSelector<OutType>::getQueryDataType(), val);
  }
};
} // namespace

void ColSqDiffSum::runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                         const size_t numbytes,
                         const std::string& columnName,
                         const QueryDataType columnDataType,
                         const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                         const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                         const std::shared_ptr<ThrustVboColumn<int64_t>>& keyCol) {
  CHECK(avg_result_);
  ThrustOpEvaluator::runMultiTypeOp<SqDiffSumEval>(thrustDataPtr, numbytes, columnName, columnDataType, buf, dataLayout, keyCol, *avg_result_);
}

/********************* DISTINCT evaluation *********************/
namespace {
template <typename T, int numElems = 1>
struct DistinctEval {
  static std::shared_ptr<AnyDataType> eval(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                                           const size_t numbytes,
                                           const std::string& columnName,
                                           const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                                           const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                                           const std::shared_ptr<ThrustVboColumn<int64_t>>& keyCol,
                                           const int64_t invalidkey) {
    // NOTE; not using count as a dependency here because we need the individual counts
    // per gpu. If we grabbed the count as a dependency we'd get the total of all
    // the entire distributed set.
    uint32_t numitems = 0;
    if (keyCol) {
      numitems = ::thrust::count_if(::thrust::device, keyCol->begin(), keyCol->end(), is_valid(invalidkey));
    } else {
      numitems = buf->numItems(dataLayout);
    }

    if (!numitems) {
      return std::make_shared<AnyDataType>(std::vector<T>());
    }

    ::thrust::device_vector<T> distinctvec(numitems);
    auto col = getThrustVboColumn<T, numElems>(thrustDataPtr, numbytes, columnName, dataLayout);
    if (keyCol) {
      ::thrust::copy_if(::thrust::device, col->begin(), col->end(),
                        keyCol->begin(), distinctvec.begin(), is_valid(invalidkey));
    } else {
      ::thrust::copy(::thrust::device, col->begin(), col->end(), distinctvec.begin());
    }

    ::thrust::sort(::thrust::device, distinctvec.begin(), distinctvec.end());
    auto newend = ::thrust::unique(::thrust::device, distinctvec.begin(), distinctvec.end());

    const auto numresults = newend - distinctvec.begin();
    std::vector<T> h_results(numresults);

    // NOTE: cuMemcpy is much faster than thrust copy routines such as std::vector<T>(resultvec.begin(), newends.first))
    // This is likely because the std::vector copy does an iteration through the iterators.
    // A direct memcpy is much, much faster.
    cuMemcpyDtoH(&h_results[0], (CUdeviceptr)::thrust::raw_pointer_cast(distinctvec.data()), numresults*sizeof(T));
    return std::make_shared<AnyDataType>(std::move(h_results));
  }
};
} // namespace

void ColDistinct::runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                        const size_t numbytes,
                        const std::string& columnName,
                        const QueryDataType columnDataType,
                        const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                        const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                        const std::shared_ptr<ThrustVboColumn<int64_t>>& keyCol) {
  ThrustOpEvaluator::runMultiTypeOp<DistinctEval>(thrustDataPtr, numbytes, columnName, columnDataType, buf, dataLayout, keyCol);
}

}  // namespace thrust
}  // namespace QueryRenderer
