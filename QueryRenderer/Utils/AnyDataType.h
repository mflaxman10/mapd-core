#ifndef QUERYRENDERER_ANYDATATYPE_H_
#define QUERYRENDERER_ANYDATATYPE_H_

#include "../Data/Types.h"
#include <boost/any.hpp>

namespace QueryRenderer {

template <typename T>
T convertType(const QueryDataType type, const boost::any& value) {
  switch (type) {
    case QueryDataType::UINT: {
      unsigned int val = boost::any_cast<unsigned int>(value);
      return static_cast<T>(val);
    }
    case QueryDataType::INT: {
      int val = boost::any_cast<int>(value);
      return static_cast<T>(val);
    }
    case QueryDataType::FLOAT: {
      float val = boost::any_cast<float>(value);
      return static_cast<T>(val);
    }
    case QueryDataType::DOUBLE: {
      double val = boost::any_cast<double>(value);
      return static_cast<T>(val);
    }
    case QueryDataType::UINT64: {
      uint64_t val = boost::any_cast<uint64_t>(value);
      return static_cast<T>(val);
    }
    case QueryDataType::INT64: {
      int64_t val = boost::any_cast<int64_t>(value);
      return static_cast<T>(val);
    }
    case QueryDataType::SYMBOL_SHAPE_ENUM: {
      int val = boost::any_cast<unsigned int>(value);
      return static_cast<T>(val);
    }
    default:
      THROW_RUNTIME_EX("Converting " + to_string(type) + " to " + typeid(T).name() + " is currently unsupported.");
  }
}

class AnyDataType {
 private:
  QueryDataType _type;
  boost::any _val;

 public:
  AnyDataType() : _type(QueryDataType::INT), _val(int(0)) {}
  AnyDataType(const QueryDataType type, const boost::any& val) : _type(type), _val(val) {}
  ~AnyDataType() {}

  void set(const QueryDataType type, const boost::any& val);
  QueryDataType getType() const { return _type; }

  template <typename T, typename std::enable_if<std::is_arithmetic<T>::value>::type* = nullptr>
  void convertToType() {
    // TODO(croot): check that when _val is converted that it is lossless?
    _val = convertType<T>(_type, _val);
    _type = TypeToQueryDataTypeSelector<T>::getQueryDataType();
  }

  void convertToType(const QueryDataType newType);

  template <typename T>
  T getVal() const {
    if (_val.empty()) {
      return T();
    }

    try {
      switch (_type) {
        case QueryDataType::INT:
          return boost::any_cast<int>(_val);
        case QueryDataType::UINT:
          return boost::any_cast<unsigned int>(_val);
        case QueryDataType::FLOAT:
          return boost::any_cast<float>(_val);
        case QueryDataType::INT64:
          return boost::any_cast<int64_t>(_val);
        case QueryDataType::UINT64:
          return boost::any_cast<uint64_t>(_val);
        case QueryDataType::DOUBLE:
          return boost::any_cast<double>(_val);
        case QueryDataType::LINE_JOIN_ENUM:
        case QueryDataType::SYMBOL_SHAPE_ENUM:
          return boost::any_cast<int>(_val);
        case QueryDataType::BOOL:
          return boost::any_cast<bool>(_val);
        case QueryDataType::COLOR:
        case QueryDataType::STRING:
        case QueryDataType::POLYGON_DOUBLE:
        case QueryDataType::LINE_DOUBLE:
          break;
      }
    } catch (boost::bad_any_cast& err) {
      THROW_RUNTIME_EX(
          "Cannot get the value of the AnyDataType. Its internals have gotten out of sync. It's labeled as a " +
          to_string(_type) + " but its value is not.");
    }

    THROW_RUNTIME_EX("Conversion of the val of AnyDataType type " + to_string(_type) + " (" +
                     std::string(_val.type().name()) + ") to type " + typeid(T()).name() + " is not supported");
    return T();
  }

  template <typename T, typename std::enable_if<::Rendering::Colors::is_color_union<T>::value>::type* = nullptr>
  const T& getColorRef() const {
    RUNTIME_EX_ASSERT(_type == QueryDataType::COLOR,
                      "Cannot get reference to a color. The AnyDataType is marked as a " + to_string(_type) + ".");

    RUNTIME_EX_ASSERT(!_val.empty(), "Cannot get reference to a color. The AnyDataType object is not initialized");

    try {
      return boost::any_cast<const ::Rendering::Colors::ColorUnion&>(_val);
    } catch (boost::bad_any_cast& err) {
      THROW_RUNTIME_EX(
          "Cannot get the value of the AnyDataType. Its internals have gotten out of sync. It's labeled as a " +
          to_string(_type) + " but its value is not.");
    }
  }

  template <typename T, typename std::enable_if<::Rendering::Colors::is_color_union<T>::value>::type* = nullptr>
  T& getColorRef() {
    return const_cast<T&>(static_cast<const AnyDataType&>(*this).getColorRef<T>());
  }

  std::string getStringVal() const;

  bool operator==(const AnyDataType& other) const;
  bool operator!=(const AnyDataType& other) const { return !operator==(other); }

  AnyDataType& operator+=(const AnyDataType& other);
  bool operator<(const AnyDataType& other) const;

  operator std::string() const;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_ANYDATATYPE_H_
