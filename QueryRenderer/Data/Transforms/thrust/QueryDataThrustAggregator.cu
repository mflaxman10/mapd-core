#include "QueryDataThrustAggregator.h"

#include "../../../Utils/thrust/ThrustGLBufferAttrItr.h"
#include "../../../Utils/NumericUtils.h"
#include <Rendering/Renderer/GL/Resources/GLLayoutBuffer.h>

#include <thrust/extrema.h>
#include <thrust/execution_policy.h>

#include <thrust/reduce.h>

namespace QueryRenderer {
namespace thrust {

namespace {

struct ColCount {
  const int64_t invalidkey;
  ColCount(const int64_t invalidkey) : invalidkey(invalidkey) {}

  struct is_valid {
    const int64_t _invalidkey;

    is_valid(const int64_t invalidkey) : _invalidkey(invalidkey) {}

    __host__ __device__ bool operator()(const int64_t& val) { return val != _invalidkey; }
  };

  template <typename T, int numElems = 1>
  AnyDataType runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                    const size_t numbytes,
                    const std::string& columnName,
                    const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                    const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                    const std::shared_ptr<ThrustVboColumn<int64_t>>& keyCol) {
    T val(0);
    if (keyCol) {
      val = ::thrust::count_if(::thrust::device, keyCol->begin(), keyCol->end(), is_valid(invalidkey));
    } else {
      val = buf->numItems(dataLayout);
    }
    return AnyDataType(TypeToQueryDataTypeSelector<T>::getQueryDataType(), val);
  }
};

struct ColValid {
  const int64_t invalidkey;
  ColValid(const int64_t invalidkey) : invalidkey(invalidkey) {}

  template <typename T, int numElems = 1>
  struct is_key_valid {
    const int64_t _invalidkey;
    const T _nullval;

    is_key_valid(const int64_t invalidkey, const T nullval) : _invalidkey(invalidkey), _nullval(nullval) {}

    __host__ __device__ bool operator()(const ::thrust::tuple<T, int64_t>& val) const {
      return ::thrust::get<1>(val) != _invalidkey && ::thrust::get<0>(val) != _nullval;
    }
  };

  template <typename T>
  struct is_valid {
    const T _nullval;

    is_valid(T nullval) : _nullval(nullval) {}

    __host__ __device__ bool operator()(const T& val) { return val != _nullval; }
  };

  template <typename T, int numElems = 1>
  AnyDataType runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                    const size_t numbytes,
                    const std::string& columnName,
                    const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                    const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                    const std::shared_ptr<ThrustVboColumn<int64_t>>& keyCol) {
    T val(0);
    auto col = getThrustVboColumn<T, numElems>(thrustDataPtr, numbytes, columnName, dataLayout);
    if (keyCol) {
      auto zip_begin = ::thrust::make_zip_iterator(::thrust::make_tuple(col->begin(), keyCol->begin()));
      auto zip_end = ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), keyCol->end()));
      val = ::thrust::count_if(
          ::thrust::device, zip_begin, zip_end, is_key_valid<T, numElems>(invalidkey, getNullValue<T>()));
    } else {
      val = ::thrust::count_if(::thrust::device, col->begin(), col->end(), is_valid<T>(getNullValue<T>()));
    }
    return AnyDataType(TypeToQueryDataTypeSelector<T>::getQueryDataType(), val);
  }
};

struct ColMissing {
  const int64_t invalidkey;
  ColMissing(const int64_t invalidkey) : invalidkey(invalidkey) {}

  template <typename T, int numElems = 1>
  struct is_key_null {
    const int64_t _invalidkey;
    const T _nullval;

    is_key_null(const int64_t invalidkey, const T nullval) : _invalidkey(invalidkey), _nullval(nullval) {}

    __host__ __device__ bool operator()(const ::thrust::tuple<T, int64_t>& val) const {
      return ::thrust::get<1>(val) != _invalidkey && ::thrust::get<0>(val) == _nullval;
    }
  };

  template <typename T>
  struct is_null {
    const T _nullval;

    is_null(T nullval) : _nullval(nullval) {}

    __host__ __device__ bool operator()(const T& val) { return val == _nullval; }
  };

  template <typename T, int numElems = 1>
  AnyDataType runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                    const size_t numbytes,
                    const std::string& columnName,
                    const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                    const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                    const std::shared_ptr<ThrustVboColumn<int64_t>>& keyCol) {
    T val(0);
    auto col = getThrustVboColumn<T, numElems>(thrustDataPtr, numbytes, columnName, dataLayout);
    if (keyCol) {
      auto zip_begin = ::thrust::make_zip_iterator(::thrust::make_tuple(col->begin(), keyCol->begin()));
      auto zip_end = ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), keyCol->end()));
      val = ::thrust::count_if(
          ::thrust::device, zip_begin, zip_end, is_key_null<T, numElems>(invalidkey, getNullValue<T>()));
    } else {
      val = ::thrust::count_if(::thrust::device, col->begin(), col->end(), is_null<T>(getNullValue<T>()));
    }
    return AnyDataType(TypeToQueryDataTypeSelector<T>::getQueryDataType(), val);
  }
};

struct ColMinimum {
  const int64_t invalidkey;
  ColMinimum(const int64_t invalidkey) : invalidkey(invalidkey) {}

  template <typename T, int numElems = 1>
  struct tupleCompare {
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

  template <typename T, int numElems = 1>
  AnyDataType runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                    const size_t numbytes,
                    const std::string& columnName,
                    const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                    const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                    const std::shared_ptr<ThrustVboColumn<int64_t>>& keyCol) {
    T val(0);
    auto col = getThrustVboColumn<T, numElems>(thrustDataPtr, numbytes, columnName, dataLayout);
    if (keyCol) {
      auto zip_begin = ::thrust::make_zip_iterator(::thrust::make_tuple(col->begin(), keyCol->begin()));
      auto zip_end = ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), keyCol->end()));
      tupleCompare<T, numElems> binary_op(invalidkey);
      auto minelem = ::thrust::min_element(::thrust::device, zip_begin, zip_end, binary_op);
      val = ::thrust::get<0>(*minelem);
    } else {
      auto minelem = ::thrust::min_element(::thrust::device, col->begin(), col->end());
      val = *minelem;
    }
    return AnyDataType(TypeToQueryDataTypeSelector<T>::getQueryDataType(), val);
  }
};

struct ColMaximum {
  const int64_t invalidkey;
  ColMaximum(const int64_t invalidkey) : invalidkey(invalidkey) {}

  template <typename T, int numElems = 1>
  struct tupleCompare {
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

  template <typename T, int numElems = 1>
  AnyDataType runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                    const size_t numbytes,
                    const std::string& columnName,
                    const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                    const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                    const std::shared_ptr<ThrustVboColumn<int64_t>>& keyCol) {
    T val(0);
    auto col = getThrustVboColumn<T, numElems>(thrustDataPtr, numbytes, columnName, dataLayout);
    if (keyCol) {
      auto zip_begin = ::thrust::make_zip_iterator(::thrust::make_tuple(col->begin(), keyCol->begin()));
      auto zip_end = ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), keyCol->end()));
      tupleCompare<T, numElems> binary_op(invalidkey);
      auto maxelem = ::thrust::max_element(::thrust::device, zip_begin, zip_end, binary_op);
      val = ::thrust::get<0>(*maxelem);
    } else {
      auto maxelem = ::thrust::max_element(::thrust::device, col->begin(), col->end());
      val = *maxelem;
    }
    return AnyDataType(TypeToQueryDataTypeSelector<T>::getQueryDataType(), val);
  }
};

struct ColSum {
  const int64_t invalidkey;
  ColSum(const int64_t invalidkey) : invalidkey(invalidkey) {}

  template <typename T, int numElems = 1>
  struct keySum {
    const int64_t _invalidkey;

    keySum(const int64_t invalidkey) : _invalidkey(invalidkey) {}

    __host__ __device__ T operator()(const ::thrust::tuple<T, int64_t>& val) const {
      if (::thrust::get<1>(val) == _invalidkey) {
        return T(0);
      }
      return ::thrust::get<0>(val);
    }
  };

  template <typename T, int numElems = 1>
  AnyDataType runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                    const size_t numbytes,
                    const std::string& columnName,
                    const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                    const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                    const std::shared_ptr<ThrustVboColumn<int64_t>>& keyCol) {
    T val(0);
    auto col = getThrustVboColumn<T, numElems>(thrustDataPtr, numbytes, columnName, dataLayout);
    if (keyCol) {
      auto zip_begin = ::thrust::make_zip_iterator(::thrust::make_tuple(col->begin(), keyCol->begin()));
      auto zip_end = ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), keyCol->end()));
      keySum<T, numElems> unary_op(invalidkey);
      ::thrust::plus<T> binary_op;
      T init(0);
      val = ::thrust::transform_reduce(zip_begin, zip_end, unary_op, init, binary_op);
    } else {
      val = ::thrust::reduce(::thrust::device, col->begin(), col->end(), T(0), ::thrust::plus<T>());
    }
    return AnyDataType(TypeToQueryDataTypeSelector<T>::getQueryDataType(), val);
  }
};

struct ColSqDiffSum {
  const int64_t invalidkey;
  ColSqDiffSum(const int64_t invalidkey) : invalidkey(invalidkey) {}

  template <typename T1, typename T2>
  struct keysquareddiff {
    const int64_t _invalidkey;
    T1 _val;

    keysquareddiff(const int64_t invalidkey, const T1& val) : _invalidkey(invalidkey), _val(val) {}

    __host__ __device__ T1 operator()(const ::thrust::tuple<T2, int64_t>& val) const {
      if (::thrust::get<1>(val) == _invalidkey) {
        return T1(0);
      }

      auto numval = ::thrust::get<0>(val);
      auto diff = static_cast<T1>(numval) - _val;
      return diff * diff;
    }
  };

  // squarediff<T> computes the squared difference from a value
  template <typename T1, typename T2>
  struct squarediff {
    T1 _val;
    squarediff(const T1& val) : _val(val) {}

    __host__ __device__ T1 operator()(const T2& x) const {
      auto diff = static_cast<T1>(x) - _val;
      return diff * diff;
    }
  };

  template <typename T, int numElems = 1>
  AnyDataType runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                    const size_t numbytes,
                    const std::string& columnName,
                    const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                    const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                    const std::shared_ptr<ThrustVboColumn<int64_t>>& keyCol,
                    const AnyDataType& mean) {
    using OutType = typename FloatingPtTypeSelector<T>::type;
    OutType val(0);
    ::thrust::plus<T> binary_op;
    OutType init(0);
    auto col = getThrustVboColumn<T, numElems>(thrustDataPtr, numbytes, columnName, dataLayout);
    if (keyCol) {
      auto zip_begin = ::thrust::make_zip_iterator(::thrust::make_tuple(col->begin(), keyCol->begin()));
      auto zip_end = ::thrust::make_zip_iterator(::thrust::make_tuple(col->end(), keyCol->end()));
      keysquareddiff<OutType, T> unary_op(invalidkey, mean.getVal<OutType>());
      T init(0);
      val = ::thrust::transform_reduce(zip_begin, zip_end, unary_op, init, binary_op);
    } else {
      squarediff<OutType, T> unary_op(mean.getVal<OutType>());
      ::thrust::plus<OutType> binary_op;
      val = ::thrust::transform_reduce(col->begin(), col->end(), unary_op, init, binary_op);
    }
    return AnyDataType(TypeToQueryDataTypeSelector<OutType>::getQueryDataType(), val);
  }
};

template <typename F, typename... Targs>
AnyDataType runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                  const size_t numbytes,
                  const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                  const std::shared_ptr<int64_t>& invalidkey,
                  const std::string& columnName,
                  const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                  Targs... Fargs) {
  const auto& attrInfo = dataLayout->getAttributeInfo(columnName);
  const auto dataType = getQueryDataTypeFromGLBufferAttrType(attrInfo.type);
  auto op = F(invalidkey ? *invalidkey : 0);
  auto offset = buf->getOffsetBytes(dataLayout);
  auto dataPtr = thrustDataPtr + offset;
  auto bytestouse = buf->getNumUsedBytes(dataLayout);

  std::shared_ptr<ThrustVboColumn<int64_t>> keycol;
  if (invalidkey && dataLayout->hasAttribute("key") &&
      dataLayout->getAttributeType("key") == ::Rendering::GL::Resources::GLBufferAttrType::INT64) {
    keycol = getThrustVboColumn<int64_t>(dataPtr, bytestouse, "key", dataLayout);
  }
  try {
    switch (dataType) {
      case QueryDataType::INT:
        return op.runOp<QueryDataTypeSelector<QueryDataType::INT>::type>(
            dataPtr, bytestouse, columnName, buf, dataLayout, keycol, Fargs...);
      case QueryDataType::UINT:
        return op.runOp<QueryDataTypeSelector<QueryDataType::UINT>::type>(
            dataPtr, bytestouse, columnName, buf, dataLayout, keycol, Fargs...);
      case QueryDataType::FLOAT:
        return op.runOp<QueryDataTypeSelector<QueryDataType::FLOAT>::type>(
            dataPtr, bytestouse, columnName, buf, dataLayout, keycol, Fargs...);
      case QueryDataType::DOUBLE:
        return op.runOp<QueryDataTypeSelector<QueryDataType::DOUBLE>::type>(
            dataPtr, bytestouse, columnName, buf, dataLayout, keycol, Fargs...);
      case QueryDataType::UINT64:
        return op.runOp<QueryDataTypeSelector<QueryDataType::UINT64>::type>(
            dataPtr, bytestouse, columnName, buf, dataLayout, keycol, Fargs...);
      case QueryDataType::INT64:
        return op.runOp<QueryDataTypeSelector<QueryDataType::INT64>::type>(
            dataPtr, bytestouse, columnName, buf, dataLayout, keycol, Fargs...);
      default:
        throw std::runtime_error("Cannot run a minimum thrust aggregation on attribute \"" + columnName +
                                 "\" of type " + to_string(dataType));
    }
  } catch (::thrust::system_error& err) {
    throw std::runtime_error(err.what());
  }
  return AnyDataType();
}

}  // namespace

AnyDataType getColumnCount(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                           const size_t numbytes,
                           const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                           const std::shared_ptr<int64_t>& invalidkey,
                           const std::string& columnName,
                           const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout) {
  return runOp<ColCount>(thrustDataPtr, numbytes, buf, invalidkey, columnName, dataLayout);
}

AnyDataType getColumnValidCount(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                                const size_t numbytes,
                                const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                                const std::shared_ptr<int64_t>& invalidkey,
                                const std::string& columnName,
                                const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout) {
  return runOp<ColValid>(thrustDataPtr, numbytes, buf, invalidkey, columnName, dataLayout);
}

AnyDataType getColumnMissingCount(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                                  const size_t numbytes,
                                  const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                                  const std::shared_ptr<int64_t>& invalidkey,
                                  const std::string& columnName,
                                  const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout) {
  return runOp<ColMissing>(thrustDataPtr, numbytes, buf, invalidkey, columnName, dataLayout);
}

AnyDataType getColumnMinimum(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                             const size_t numbytes,
                             const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                             const std::shared_ptr<int64_t>& invalidkey,
                             const std::string& columnName,
                             const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout) {
  return runOp<ColMinimum>(thrustDataPtr, numbytes, buf, invalidkey, columnName, dataLayout);
}

AnyDataType getColumnMaximum(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                             const size_t numbytes,
                             const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                             const std::shared_ptr<int64_t>& invalidkey,
                             const std::string& columnName,
                             const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout) {
  return runOp<ColMaximum>(thrustDataPtr, numbytes, buf, invalidkey, columnName, dataLayout);
}

AnyDataType getColumnSum(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                         const size_t numbytes,
                         const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                         const std::shared_ptr<int64_t>& invalidkey,
                         const std::string& columnName,
                         const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout) {
  return runOp<ColSum>(thrustDataPtr, numbytes, buf, invalidkey, columnName, dataLayout);
}

AnyDataType getColumnSqDiffSum(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                               const size_t numbytes,
                               const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                               const std::shared_ptr<int64_t>& invalidkey,
                               const std::string& columnName,
                               const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                               const AnyDataType& mean) {
  return runOp<ColSqDiffSum>(thrustDataPtr, numbytes, buf, invalidkey, columnName, dataLayout, mean);
}

}  // namespace thrust
}  // namespace QueryRenderer
