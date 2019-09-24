#include "AnyDataType.h"
#include <GfxDriver/Colors/ColorUnion.h>
#include <GfxDriver/Colors/Utils.h>
#include "../Marks/Enums.h"

namespace QueryRenderer {

void AnyDataType::set(const QueryDataType type, const boost::any& val) {
  _type = type;
  _val = val;
  _sz = -1;
}

void AnyDataType::convertToType(const QueryDataType newType) {
  if (newType == _type) {
    return;
  }

  RUNTIME_EX_ASSERT(isArithmeticQueryDataType(newType),
                    "Cannot convert from data type: " + to_string(_type) +
                        " to data type: " + to_string(_type) +
                        ". Can only convert between numeric types.");

  switch (newType) {
    case QueryDataType::UINT:
      convertToType<unsigned int>();
      break;
    case QueryDataType::INT:
      convertToType<int>();
      break;
    case QueryDataType::FLOAT:
      convertToType<float>();
      break;
    case QueryDataType::DOUBLE:
      convertToType<double>();
      break;
    case QueryDataType::UINT64:
      convertToType<uint64_t>();
      break;
    case QueryDataType::INT64:
      convertToType<int64_t>();
      break;
    default:
      CHECK(false) << "Should not have reached this point" << std::endl;
      break;
  }
}

std::string AnyDataType::getStringVal() const {
  RUNTIME_EX_ASSERT(_sz == -1,
                    "Can only call getStringVal() on a singular value AnyDataType "
                    "string. This particular type is a vector of size " +
                        std::to_string(_sz) + " of type " + to_string(_type) + ".");

  // TODO(croot): support converting any type to a string
  RUNTIME_EX_ASSERT(
      _type == QueryDataType::STRING,
      "Cannot extract a string from the AnyDataType object. It is marked as a " +
          to_string(_type) + ".");
  if (_val.empty()) {
    return "";
  }

  try {
    return boost::any_cast<std::string>(_val);
  } catch (boost::bad_any_cast& err) {
    THROW_RUNTIME_EX(
        "Cannot get a string value of the AnyDataType. Its internals have gotten out of "
        "sync. It's labeled as a " +
        to_string(_type) + " but its value is not.");
  }
}

bool AnyDataType::operator==(const AnyDataType& other) const {
  if (_type != other._type || _val.type() != other._val.type() || _sz != other._sz) {
    return false;
  } else if (_val.empty()) {
    // both are empty, so they're equal
    return true;
  }

  try {
    switch (_type) {
      case QueryDataType::INT: {
        if (_sz == -1) {
          return boost::any_cast<int>(_val) == boost::any_cast<int>(other._val);
        } else {
          return boost::any_cast<const std::vector<int>&>(_val) ==
                 boost::any_cast<const std::vector<int>&>(other._val);
        }
      }
      case QueryDataType::UINT: {
        if (_sz == -1) {
          return boost::any_cast<unsigned int>(_val) ==
                 boost::any_cast<unsigned int>(other._val);
        } else {
          return boost::any_cast<const std::vector<unsigned int>&>(_val) ==
                 boost::any_cast<const std::vector<unsigned int>&>(other._val);
        }
      }
      case QueryDataType::FLOAT: {
        if (_sz == -1) {
          return boost::any_cast<float>(_val) == boost::any_cast<float>(other._val);
        } else {
          return boost::any_cast<const std::vector<float>&>(_val) ==
                 boost::any_cast<const std::vector<float>&>(other._val);
        }
      }
      case QueryDataType::INT64: {
        if (_sz == -1) {
          return boost::any_cast<int64_t>(_val) == boost::any_cast<int64_t>(other._val);
        } else {
          return boost::any_cast<const std::vector<int64_t>&>(_val) ==
                 boost::any_cast<const std::vector<int64_t>&>(other._val);
        }
      }
      case QueryDataType::UINT64: {
        if (_sz == -1) {
          return boost::any_cast<uint64_t>(_val) == boost::any_cast<uint64_t>(other._val);
        } else {
          return boost::any_cast<const std::vector<uint64_t>&>(_val) ==
                 boost::any_cast<const std::vector<uint64_t>&>(other._val);
        }
      }
      case QueryDataType::DOUBLE: {
        if (_sz == -1) {
          return boost::any_cast<double>(_val) == boost::any_cast<double>(other._val);
        } else {
          return boost::any_cast<const std::vector<double>&>(_val) ==
                 boost::any_cast<const std::vector<double>&>(other._val);
        }
      }
      case QueryDataType::LINE_JOIN_ENUM:
      case QueryDataType::SYMBOL_SHAPE_ENUM:
      case QueryDataType::ANGLE_UNIT_ENUM: {
        if (_sz == -1) {
          return boost::any_cast<int>(_val) == boost::any_cast<int>(other._val);
        } else {
          return boost::any_cast<const std::vector<int>&>(_val) ==
                 boost::any_cast<const std::vector<int>&>(other._val);
        }
      }
      case QueryDataType::COLOR: {
        if (_sz == -1) {
          return getColorRef<::GfxDriver::ColorUnion>() ==
                 other.getColorRef<::GfxDriver::ColorUnion>();
        } else {
          return boost::any_cast<const std::vector<::GfxDriver::ColorUnion>&>(_val) ==
                 boost::any_cast<const std::vector<::GfxDriver::ColorUnion>&>(other._val);
        }
      }
      case QueryDataType::STRING: {
        if (_sz == -1) {
          return getStringVal() == other.getStringVal();
        } else {
          return boost::any_cast<const std::vector<std::string>&>(_val) ==
                 boost::any_cast<const std::vector<std::string>&>(other._val);
        }
      }
      case QueryDataType::BOOL: {
        if (_sz == -1) {
          return boost::any_cast<bool>(_val) == boost::any_cast<bool>(other._val);
        } else {
          return boost::any_cast<const std::vector<bool>&>(_val) ==
                 boost::any_cast<const std::vector<bool>&>(other._val);
        }
      }
      case QueryDataType::POLYGON_DOUBLE:
        CHECK(false);
      case QueryDataType::LINE_DOUBLE:
        CHECK(false);
    }
  } catch (boost::bad_any_cast& err) {
    THROW_RUNTIME_EX(
        "Cannot compare AnyDataTypes. The internals of one of the objects have gotten "
        "out of sync. The object left "
        "of the operand is labeled as a " +
        to_string(_type) + " and its value is a " + _val.type().name() +
        ". The object to the right of the operand is labeled as a " +
        to_string(other._type) + " and its value is a " + other._val.type().name() + ".");
  }

  return false;
}

namespace {
template <typename T>
T addAny(const boost::any& val1, const boost::any& val2) {
  const auto v1 = boost::any_cast<T>(val1);
  const auto v2 = boost::any_cast<T>(val2);
  if (isNullValue(v2)) {
    // NOTE: this will also handle the case where v1 & v2 are null,
    // which just returns NULL
    return v1;
  } else if (isNullValue(v1)) {
    return v2;
  } else {
    return v1 + v2;
  }
}

template <typename T>
bool minCompareAny(const boost::any& lhs, const boost::any& rhs) {
  // used as the compare function object for std::min calls
  // Valid values will therefore be less than nulls.
  const auto v1 = boost::any_cast<T>(lhs);
  const auto v2 = boost::any_cast<T>(rhs);
  if (isNullValue(v2)) {
    return true;
  } else if (isNullValue(v1)) {
    return false;
  }
  return v1 < v2;
}

template <typename T>
bool maxCompareAny(const boost::any& lhs, const boost::any& rhs) {
  // used as the compare function object for std::max calls.
  // This is still a less-than operator, but it needs to handle nulls differently than the
  // minCompareAny. NULLs in std::max are considered less than valid values in this
  // context.
  const auto v1 = boost::any_cast<T>(lhs);
  const auto v2 = boost::any_cast<T>(rhs);
  if (isNullValue(v2)) {
    return false;
  } else if (isNullValue(v1)) {
    return true;
  }
  return v1 < v2;
}
}  // namespace

AnyDataType& AnyDataType::operator+=(const QueryRenderer::AnyDataType& other) {
  RUNTIME_EX_ASSERT(_sz == -1 && other._sz == -1,
                    "Cannot perform operator += on AnyDataType array objects. The object "
                    "left of the operand is of size " +
                        std::to_string(_sz) +
                        ". And the object to the right of the operand is of size " +
                        std::to_string(other._sz));

  RUNTIME_EX_ASSERT(_type == other._type,
                    "Cannot perform operator += on AnyDataType objects of different "
                    "types. The object left of the "
                    "operand is labeled as a " +
                        to_string(_type) +
                        ". The object to the right of the operand is labeled as a " +
                        to_string(other._type) + ".");
  if (_val.empty()) {
    _val = other._val;
  } else if (!other._val.empty()) {
    try {
      switch (_type) {
        case QueryDataType::INT: {
          _val = addAny<int>(_val, other._val);
          break;
        }
        case QueryDataType::UINT: {
          _val = addAny<unsigned int>(_val, other._val);
          break;
        }
        case QueryDataType::FLOAT: {
          _val = addAny<float>(_val, other._val);
          break;
        }
        case QueryDataType::INT64: {
          _val = addAny<int64_t>(_val, other._val);
          break;
        }
        case QueryDataType::UINT64: {
          _val = addAny<uint64_t>(_val, other._val);
          break;
        }
        case QueryDataType::DOUBLE: {
          _val = addAny<double>(_val, other._val);
          break;
        }
        case QueryDataType::STRING:
          _val = getStringVal() + other.getStringVal();
          break;
        case QueryDataType::LINE_JOIN_ENUM:
        case QueryDataType::SYMBOL_SHAPE_ENUM:
        case QueryDataType::ANGLE_UNIT_ENUM:
        case QueryDataType::COLOR:
        case QueryDataType::BOOL:
        case QueryDataType::POLYGON_DOUBLE:
        case QueryDataType::LINE_DOUBLE:
          CHECK(false);
      }
    } catch (boost::bad_any_cast& err) {
      THROW_RUNTIME_EX(
          "Cannot perform operator += on AnyDataTypes. The internals of one of the "
          "objects have gotten out of sync. "
          "The object left "
          "of the operand is labeled as a " +
          to_string(_type) + " and its value is a " + _val.type().name() +
          ". The object to the right of the operand is labeled as a " +
          to_string(other._type) + " and its value is a " + other._val.type().name() +
          ".");
    }
  }

  return *this;
}

AnyDataType::operator std::string() const {
  std::string rtn = "{type: " + to_string(_type) + " val: ";
  if (_val.empty()) {
    rtn += "empty";
  }

  if (_sz == -1) {
    try {
      switch (_type) {
        case QueryDataType::INT:
          rtn += std::to_string(boost::any_cast<int>(_val));
          return rtn;
        case QueryDataType::UINT:
          rtn += std::to_string(boost::any_cast<unsigned int>(_val));
          return rtn;
        case QueryDataType::FLOAT:
          rtn += std::to_string(boost::any_cast<float>(_val));
          return rtn;
        case QueryDataType::INT64:
          rtn += std::to_string(boost::any_cast<int64_t>(_val));
          return rtn;
        case QueryDataType::UINT64:
          rtn += std::to_string(boost::any_cast<uint64_t>(_val));
          return rtn;
        case QueryDataType::DOUBLE:
          rtn += std::to_string(boost::any_cast<double>(_val));
          return rtn;
        case QueryDataType::COLOR:
          rtn += std::string(boost::any_cast<::GfxDriver::ColorUnion>(_val));
          return rtn;
        case QueryDataType::STRING:
          rtn += std::string(boost::any_cast<std::string>(_val));
          return rtn;
        case QueryDataType::BOOL:
          rtn += std::to_string(boost::any_cast<bool>(_val));
          return rtn;
        case QueryDataType::LINE_JOIN_ENUM:
          rtn += to_string(static_cast<LineJoinType>(boost::any_cast<int>(_val)));
          return rtn;
        case QueryDataType::SYMBOL_SHAPE_ENUM:
          rtn += to_string(static_cast<SymbolShapeType>(boost::any_cast<int>(_val)));
          return rtn;
        case QueryDataType::ANGLE_UNIT_ENUM:
          rtn += to_string(static_cast<AngleUnit>(boost::any_cast<int>(_val)));
          return rtn;
        case QueryDataType::POLYGON_DOUBLE:
          break;
        case QueryDataType::LINE_DOUBLE:
          break;
      }
    } catch (boost::bad_any_cast& err) {
      THROW_RUNTIME_EX(
          "Cannot convert AnyDataType to a string. Its internals have gotten out of "
          "sync. It's labeled as a " +
          to_string(_type) + " but its value is not.");
    }

    THROW_RUNTIME_EX("Conversion of AnyDataType type " + to_string(_type) +
                     " to a string is not yet supported");
  } else {
    rtn += "vector of size " + std::to_string(_sz);
  }
  rtn += "}";

  return rtn;
}

bool AnyDataType::minCompare(const AnyDataType& lhs, const AnyDataType& rhs) {
  RUNTIME_EX_ASSERT(lhs._sz == -1 && rhs._sz == -1,
                    "Cannot perform min compare on AnyDataType array objects. The object "
                    "left of the operand is of size " +
                        std::to_string(lhs._sz) +
                        ". And the object to the right of the operand is of size " +
                        std::to_string(rhs._sz));

  RUNTIME_EX_ASSERT(lhs.getType() == rhs.getType(),
                    "Cannot perform min compare on AnyDataType objects of different "
                    "types. The object left of the "
                    "operand is labeled as a " +
                        to_string(lhs.getType()) +
                        ". The object to the right of the operand is labeled as a " +
                        to_string(rhs.getType()) + ".");

  RUNTIME_EX_ASSERT(!lhs._val.empty() && !rhs._val.empty(),
                    "Cannot perform min compare on empty AnyDataType objects.");
  try {
    switch (lhs.getType()) {
      case QueryDataType::INT:
        return minCompareAny<int>(lhs._val, rhs._val);
      case QueryDataType::UINT:
        return minCompareAny<unsigned int>(lhs._val, rhs._val);
      case QueryDataType::FLOAT:
        return minCompareAny<float>(lhs._val, rhs._val);
      case QueryDataType::INT64:
        return minCompareAny<int64_t>(lhs._val, rhs._val);
      case QueryDataType::UINT64:
        return minCompareAny<uint64_t>(lhs._val, rhs._val);
      case QueryDataType::DOUBLE:
        return minCompareAny<double>(lhs._val, rhs._val);
      case QueryDataType::STRING:
        return lhs.getStringVal() < rhs.getStringVal();
      case QueryDataType::LINE_JOIN_ENUM:
      case QueryDataType::SYMBOL_SHAPE_ENUM:
      case QueryDataType::ANGLE_UNIT_ENUM:
      case QueryDataType::COLOR:
      case QueryDataType::BOOL:
      case QueryDataType::POLYGON_DOUBLE:
      case QueryDataType::LINE_DOUBLE:
        CHECK(false);
    }
  } catch (boost::bad_any_cast& err) {
    THROW_RUNTIME_EX(
        "Cannot perform min compare on AnyDataTypes. The internals of one of the objects "
        "have gotten out of sync. The object left of the operand is labeled as a " +
        to_string(lhs.getType()) + " and its value is a " + lhs._val.type().name() +
        ". The object to the right of the operand is labeled as a " +
        to_string(rhs.getType()) + " and its value is a " + rhs._val.type().name() + ".");
  }

  return false;
}

bool AnyDataType::maxCompare(const AnyDataType& lhs, const AnyDataType& rhs) {
  RUNTIME_EX_ASSERT(lhs._sz == -1 && rhs._sz == -1,
                    "Cannot perform max compare on AnyDataType array objects. The object "
                    "left of the operand is of size " +
                        std::to_string(lhs._sz) +
                        ". And the object to the right of the operand is of size " +
                        std::to_string(rhs._sz));

  RUNTIME_EX_ASSERT(lhs.getType() == rhs.getType(),
                    "Cannot perform max compare on AnyDataType objects of different "
                    "types. The object left of the "
                    "operand is labeled as a " +
                        to_string(lhs.getType()) +
                        ". The object to the right of the operand is labeled as a " +
                        to_string(rhs.getType()) + ".");

  RUNTIME_EX_ASSERT(!lhs._val.empty() && !rhs._val.empty(),
                    "Cannot perform max compare on empty AnyDataType objects.");
  try {
    switch (lhs.getType()) {
      case QueryDataType::INT:
        return maxCompareAny<int>(lhs._val, rhs._val);
      case QueryDataType::UINT:
        return maxCompareAny<unsigned int>(lhs._val, rhs._val);
      case QueryDataType::FLOAT:
        return maxCompareAny<float>(lhs._val, rhs._val);
      case QueryDataType::INT64:
        return maxCompareAny<int64_t>(lhs._val, rhs._val);
      case QueryDataType::UINT64:
        return maxCompareAny<uint64_t>(lhs._val, rhs._val);
      case QueryDataType::DOUBLE:
        return maxCompareAny<double>(lhs._val, rhs._val);
      case QueryDataType::STRING:
        return lhs.getStringVal() > rhs.getStringVal();
      case QueryDataType::LINE_JOIN_ENUM:
      case QueryDataType::SYMBOL_SHAPE_ENUM:
      case QueryDataType::ANGLE_UNIT_ENUM:
      case QueryDataType::COLOR:
      case QueryDataType::BOOL:
      case QueryDataType::POLYGON_DOUBLE:
      case QueryDataType::LINE_DOUBLE:
        CHECK(false);
    }
  } catch (boost::bad_any_cast& err) {
    THROW_RUNTIME_EX(
        "Cannot perform max compare on AnyDataTypes. The internals of one of the objects "
        "have gotten out of sync. The object left of the operand is labeled as a " +
        to_string(lhs.getType()) + " and its value is a " + lhs._val.type().name() +
        ". The object to the right of the operand is labeled as a " +
        to_string(rhs.getType()) + " and its value is a " + rhs._val.type().name() + ".");
  }

  return false;
}

}  // namespace QueryRenderer
