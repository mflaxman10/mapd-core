#ifndef QUERYRENDERER_ANYDATATYPE_H_
#define QUERYRENDERER_ANYDATATYPE_H_

#include <boost/any.hpp>
#include "../Data/Types.h"
#include "NumericUtils.h"

namespace QueryRenderer {

template <typename T>
T convertType(const QueryDataType type,
              const boost::any& value,
              const bool ignore_null = false) {
  switch (type) {
    case QueryDataType::UINT: {
      unsigned int val = boost::any_cast<unsigned int>(value);
      return !ignore_null && isNullValue(val) ? getNullValue<T>() : static_cast<T>(val);
    }
    case QueryDataType::INT: {
      int val = boost::any_cast<int>(value);
      return !ignore_null && isNullValue(val) ? getNullValue<T>() : static_cast<T>(val);
    }
    case QueryDataType::FLOAT: {
      float val = boost::any_cast<float>(value);
      return !ignore_null && isNullValue(val) ? getNullValue<T>() : static_cast<T>(val);
    }
    case QueryDataType::DOUBLE: {
      double val = boost::any_cast<double>(value);
      return !ignore_null && isNullValue(val) ? getNullValue<T>() : static_cast<T>(val);
    }
    case QueryDataType::UINT64: {
      uint64_t val = boost::any_cast<uint64_t>(value);
      return !ignore_null && isNullValue(val) ? getNullValue<T>() : static_cast<T>(val);
    }
    case QueryDataType::INT64: {
      int64_t val = boost::any_cast<int64_t>(value);
      return !ignore_null && isNullValue(val) ? getNullValue<T>() : static_cast<T>(val);
    }
    case QueryDataType::BOOL: {
      bool val = boost::any_cast<bool>(value);
      return static_cast<T>(val);
    }
    case QueryDataType::LINE_JOIN_ENUM:
    case QueryDataType::SYMBOL_SHAPE_ENUM:
    case QueryDataType::ANGLE_UNIT_ENUM: {
      int val;
      try {
        val = boost::any_cast<unsigned int>(value);
      } catch (const boost::bad_any_cast&) {
        val = boost::any_cast<int>(value);
      }
      return static_cast<T>(val);
    }
    case QueryDataType::STRING:
    case QueryDataType::COLOR:
    case QueryDataType::POLYGON_DOUBLE:
    case QueryDataType::LINE_DOUBLE:
      THROW_RUNTIME_EX("Converting " + to_string(type) + " to " + typeid(T).name() +
                       " is currently unsupported.");
  }

  return T();
}

namespace details {
template <typename T>
std::vector<T> convertVectorType(const QueryDataType type,
                                 const boost::any& value,
                                 const bool ignore_null = false) {
  std::vector<T> rtn;
  switch (type) {
    case QueryDataType::UINT: {
      auto val = boost::any_cast<std::vector<unsigned int>>(value);
      rtn.resize(val.size());
      for (size_t i = 0; i < val.size(); ++i) {
        rtn[i] = !ignore_null && isNullValue(val[i]) ? getNullValue<T>()
                                                     : static_cast<T>(val[i]);
      }
      break;
    }
    case QueryDataType::INT: {
      auto val = boost::any_cast<std::vector<int>>(value);
      rtn.resize(val.size());
      for (size_t i = 0; i < val.size(); ++i) {
        rtn[i] = !ignore_null && isNullValue(val[i]) ? getNullValue<T>()
                                                     : static_cast<T>(val[i]);
      }
      break;
    }
    case QueryDataType::FLOAT: {
      auto val = boost::any_cast<std::vector<float>>(value);
      rtn.resize(val.size());
      for (size_t i = 0; i < val.size(); ++i) {
        rtn[i] = !ignore_null && isNullValue(val[i]) ? getNullValue<T>()
                                                     : static_cast<T>(val[i]);
      }
      break;
    }
    case QueryDataType::DOUBLE: {
      auto val = boost::any_cast<std::vector<double>>(value);
      rtn.resize(val.size());
      for (size_t i = 0; i < val.size(); ++i) {
        rtn[i] = !ignore_null && isNullValue(val[i]) ? getNullValue<T>()
                                                     : static_cast<T>(val[i]);
      }
      break;
    }
    case QueryDataType::UINT64: {
      auto val = boost::any_cast<std::vector<uint64_t>>(value);
      rtn.resize(val.size());
      for (size_t i = 0; i < val.size(); ++i) {
        rtn[i] = !ignore_null && isNullValue(val[i]) ? getNullValue<T>()
                                                     : static_cast<T>(val[i]);
      }
      break;
    }
    case QueryDataType::INT64: {
      auto val = boost::any_cast<std::vector<int64_t>>(value);
      rtn.resize(val.size());
      for (size_t i = 0; i < val.size(); ++i) {
        rtn[i] = !ignore_null && isNullValue(val[i]) ? getNullValue<T>()
                                                     : static_cast<T>(val[i]);
      }
      break;
    }
    case QueryDataType::BOOL: {
      auto val = boost::any_cast<std::vector<bool>>(value);
      rtn.resize(val.size());
      for (size_t i = 0; i < val.size(); ++i) {
        rtn[i] = static_cast<T>(val[i]);
      }
      break;
    }
    case QueryDataType::LINE_JOIN_ENUM:
    case QueryDataType::SYMBOL_SHAPE_ENUM:
    case QueryDataType::ANGLE_UNIT_ENUM: {
      auto val = boost::any_cast<std::vector<unsigned int>>(value);
      rtn.resize(val.size());
      for (size_t i = 0; i < val.size(); ++i) {
        rtn[i] = static_cast<T>(val[i]);
      }
      break;
    }
    case QueryDataType::STRING:
    case QueryDataType::COLOR:
    case QueryDataType::POLYGON_DOUBLE:
    case QueryDataType::LINE_DOUBLE:
      THROW_RUNTIME_EX("Converting an vector of type " + to_string(type) + " to " +
                       typeid(T).name() + " is currently unsupported.");
  }
  return rtn;
}

template <typename T>
T convertTypeAtIndex(const QueryDataType type,
                     const boost::any& value,
                     const size_t idx,
                     const bool ignore_null = false) {
  switch (type) {
    case QueryDataType::UINT: {
      auto val = boost::any_cast<std::vector<unsigned int>>(value);
      CHECK_LE(idx, val.size());
      return !ignore_null && isNullValue(val[idx]) ? getNullValue<T>()
                                                   : static_cast<T>(val[idx]);
      break;
    }
    case QueryDataType::INT: {
      auto val = boost::any_cast<std::vector<int>>(value);
      CHECK_LE(idx, val.size());
      return !ignore_null && isNullValue(val[idx]) ? getNullValue<T>()
                                                   : static_cast<T>(val[idx]);
      break;
    }
    case QueryDataType::FLOAT: {
      auto val = boost::any_cast<std::vector<float>>(value);
      CHECK_LE(idx, val.size());
      return !ignore_null && isNullValue(val[idx]) ? getNullValue<T>()
                                                   : static_cast<T>(val[idx]);
      break;
    }
    case QueryDataType::DOUBLE: {
      auto val = boost::any_cast<std::vector<double>>(value);
      CHECK_LE(idx, val.size());
      return !ignore_null && isNullValue(val[idx]) ? getNullValue<T>()
                                                   : static_cast<T>(val[idx]);
      break;
    }
    case QueryDataType::UINT64: {
      auto val = boost::any_cast<std::vector<uint64_t>>(value);
      CHECK_LE(idx, val.size());
      return !ignore_null && isNullValue(val[idx]) ? getNullValue<T>()
                                                   : static_cast<T>(val[idx]);
      break;
    }
    case QueryDataType::INT64: {
      auto val = boost::any_cast<std::vector<int64_t>>(value);
      CHECK_LE(idx, val.size());
      return !ignore_null && isNullValue(val[idx]) ? getNullValue<T>()
                                                   : static_cast<T>(val[idx]);
      break;
    }
    case QueryDataType::BOOL: {
      auto val = boost::any_cast<std::vector<bool>>(value);
      CHECK_LE(idx, val.size());
      return static_cast<T>(val[idx]);
      break;
    }
    case QueryDataType::LINE_JOIN_ENUM:
    case QueryDataType::SYMBOL_SHAPE_ENUM:
    case QueryDataType::ANGLE_UNIT_ENUM: {
      auto val = boost::any_cast<std::vector<unsigned int>>(value);
      CHECK_LE(idx, val.size());
      return static_cast<T>(val[idx]);
      break;
    }
    case QueryDataType::STRING:
    case QueryDataType::COLOR:
    case QueryDataType::POLYGON_DOUBLE:
    case QueryDataType::LINE_DOUBLE:
      THROW_RUNTIME_EX("Converting an vector of type " + to_string(type) + " to " +
                       typeid(T).name() + " is currently unsupported.");
  }
  return T();
}
}  // namespace details

class AnyDataType {
 private:
  QueryDataType _type;
  boost::any _val;
  ssize_t _sz;

 public:
  AnyDataType() : _type(QueryDataType::INT), _val(int(0)), _sz(-1) {}
  AnyDataType(const QueryDataType type, const boost::any& val)
      : _type(type), _val(val), _sz(-1) {}

  template <typename T,
            typename std::enable_if<std::is_arithmetic<T>::value>::type* = nullptr>
  AnyDataType(const std::vector<T>& vals)
      : _type(TypeToQueryDataTypeSelector<T>::getQueryDataType())
      , _val(vals)
      , _sz(vals.size()) {}

  template <typename T,
            typename std::enable_if<std::is_arithmetic<T>::value>::type* = nullptr>
  AnyDataType(const std::vector<T>&& vals)
      : _type(TypeToQueryDataTypeSelector<T>::getQueryDataType())
      , _val(std::move(vals))
      , _sz(vals.size()) {}

  ~AnyDataType() {}

  void set(const QueryDataType type, const boost::any& val);

  template <typename T,
            typename std::enable_if<std::is_arithmetic<T>::value>::type* = nullptr>
  void set(const std::vector<T>& vals) {
    _type = TypeToQueryDataTypeSelector<T>::getQueryDataType();
    _val = vals;
    _sz = vals.size();
  }

  template <typename T,
            typename std::enable_if<std::is_arithmetic<T>::value>::type* = nullptr>
  void set(const std::vector<T>&& vals) {
    _type = TypeToQueryDataTypeSelector<T>::getQueryDataType();
    _val = std::move(vals);
    _sz = vals.size();
  }

  QueryDataType getType() const { return _type; }
  size_t size() const { return (_sz == -1 ? 1 : _sz); }
  bool isVector() const { return _sz > -1; }

  template <typename T,
            typename std::enable_if<std::is_arithmetic<T>::value>::type* = nullptr>
  void convertToType() {
    // TODO(croot): check that when _val is converted that it is lossless?
    if (_sz == -1) {
      _val = convertType<T>(_type, _val);
    } else {
      _val = details::convertVectorType<T>(_type, _val);
    }

    _type = TypeToQueryDataTypeSelector<T>::getQueryDataType();
  }

  void convertToType(const QueryDataType newType);

  template <typename T>
  T getVal() const {
    RUNTIME_EX_ASSERT(_sz == -1,
                      "Can only call getVal() on a singular value AnyDataType. This "
                      "particular type is a vector of size " +
                          std::to_string(_sz) + " of type " + to_string(_type) + ".");

    if (_val.empty()) {
      return T();
    }

    try {
      return convertType<T>(_type, _val);
    } catch (boost::bad_any_cast& err) {
      THROW_RUNTIME_EX(
          "Cannot get the value of the AnyDataType. Its internals have gotten out of "
          "sync. It's labeled as a " +
          to_string(_type) + " but its value is not. The value is a " +
          _val.type().name());
    }

    return T();
  }

  template <typename T>
  T getValAtIndex(const size_t idx) const {
    RUNTIME_EX_ASSERT(_sz != -1,
                      "Can only call getValAtIndex() on a vector valued AnyDataType. "
                      "This AnyDataType is a " +
                          std::string(*this) + ".");
    RUNTIME_EX_ASSERT(!_val.empty(), "The AnyDataType is empty. Cannot get vector data.");
    RUNTIME_EX_ASSERT(idx < static_cast<size_t>(_sz),
                      "Invalid index " + std::to_string(idx) +
                          ". It exceeds the array size of " + std::to_string(_sz) + ".");

    try {
      return details::convertTypeAtIndex<T>(_type, _val, idx);
    } catch (boost::bad_any_cast& err) {
      THROW_RUNTIME_EX(
          "Cannot get the value of the AnyDataType. Its internals have gotten out of "
          "sync. It's labeled as a " +
          to_string(_type) + " but its value is not. The value is a " +
          _val.type().name());
    }

    return T();
  }

  template <typename T>
  std::vector<T> getVectorVal() const {
    RUNTIME_EX_ASSERT(_sz != -1,
                      "Can only call getVectorVal() on an vector value AnyDataType. This "
                      "AnyDataType is a " +
                          std::string(*this) + ".");

    if (_val.empty()) {
      return std::vector<T>();
    }

    try {
      return details::convertVectorType<T>(_type, _val);
    } catch (boost::bad_any_cast& err) {
      THROW_RUNTIME_EX(
          "Cannot get the value of the AnyDataType. Its internals have gotten out of "
          "sync. It's labeled as a vector of "
          "type " +
          to_string(_type) + " with size " + std::to_string(_sz) +
          " but its value is not. The value is a " + _val.type().name());
    }

    return std::vector<T>();
  }

  template <typename T>
  const std::vector<T>& getVectorRef() const {
    RUNTIME_EX_ASSERT(_sz != -1,
                      "Can only call getVectorRef() on an vector value AnyDataType. This "
                      "AnyDataType is a " +
                          std::string(*this) + ".");

    RUNTIME_EX_ASSERT(!_val.empty(),
                      "The AnyDataType is empty. Cannot get vector reference.");

    auto datatype = TypeToQueryDataTypeSelector<T>::getQueryDataType();
    RUNTIME_EX_ASSERT(datatype == _type,
                      "Cannot retrieve the vector reference. Attempting to get a vector "
                      "reference of type " +
                          to_string(datatype) +
                          ", but the AnyDataType is storing a vector of type " +
                          to_string(_type) + ". These must match.");
    try {
      return boost::any_cast<const std::vector<T>&>(_val);
    } catch (boost::bad_any_cast& err) {
      THROW_RUNTIME_EX(
          "Cannot get the vector reference of the AnyDataType. Its internals have gotten "
          "out of sync. It's labeled as "
          "a vector of "
          "type " +
          to_string(_type) + " with size " + std::to_string(_sz) +
          " but its value is not. The value is a " + _val.type().name());
    }
  }

  template <
      typename T,
      typename std::enable_if<::GfxDriver::is_color_union<T>::value>::type* = nullptr>
  const T& getColorRef() const {
    RUNTIME_EX_ASSERT(_sz == -1,
                      "Can only call getColorRef() on a singular value AnyDataType. This "
                      "particular type is a vector of size " +
                          std::to_string(_sz) + " of type " + to_string(_type) + ".");

    RUNTIME_EX_ASSERT(_type == QueryDataType::COLOR,
                      "Cannot get reference to a color. The AnyDataType is marked as a " +
                          to_string(_type) + ".");

    RUNTIME_EX_ASSERT(
        !_val.empty(),
        "Cannot get reference to a color. The AnyDataType object is not initialized");

    try {
      return boost::any_cast<const ::GfxDriver::ColorUnion&>(_val);
    } catch (boost::bad_any_cast& err) {
      THROW_RUNTIME_EX(
          "Cannot get the value of the AnyDataType. Its internals have gotten out of "
          "sync. It's labeled as a " +
          to_string(_type) + " but its value is not.");
    }
  }

  template <
      typename T,
      typename std::enable_if<::GfxDriver::is_color_union<T>::value>::type* = nullptr>
  T& getColorRef() {
    return const_cast<T&>(static_cast<const AnyDataType&>(*this).getColorRef<T>());
  }

  std::string getStringVal() const;

  bool operator==(const AnyDataType& other) const;
  bool operator!=(const AnyDataType& other) const { return !operator==(other); }

  AnyDataType& operator+=(const AnyDataType& other);

  operator std::string() const;

  // used as the compare function for std::min() calls
  static bool minCompare(const AnyDataType& lhs, const AnyDataType& rhs);

  // used as the compare function for std::max() calls. This is still a less-than
  // operator, but NULLs are handled differently than minCompare
  static bool maxCompare(const AnyDataType& lhs, const AnyDataType& rhs);

  friend bool minCompare(const AnyDataType& lhs, const AnyDataType& rhs);
  friend bool maxCompare(const AnyDataType& lhs, const AnyDataType& rhs);
};

using AnyDataTypeShPtr = std::shared_ptr<AnyDataType>;
using AggDataList = std::vector<AnyDataTypeShPtr>;

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_ANYDATATYPE_H_
