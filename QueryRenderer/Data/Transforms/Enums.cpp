#include "Enums.h"
#include "../../Utils/StringUtils.h"
#include <Rendering/RenderError.h>

namespace QueryRenderer {

std::string to_string(const XformType value) {
  switch (value) {
    case XformType::AGGREGATE:
      return "AGGREGATE";
    case XformType::FORMULA:
      return "FORMULA";
    case XformType::MAX_XFORM_TYPE:
      CHECK(false);
  }

  return "";
}

int convertStringToXformTypeEnum(const std::string& val) {
  std::string uppercase = makeUpperCase(val);

  if (uppercase == to_string(XformType::AGGREGATE)) {
    return static_cast<int>(XformType::AGGREGATE);
  } else if (uppercase == to_string(XformType::FORMULA)) {
    return static_cast<int>(XformType::FORMULA);
  }

  return -1;
}

std::string getXformTypesAsStr() {
  return enum_to_string<XformType>(
      static_cast<XformType>(0), XformType::MAX_XFORM_TYPE, static_cast<std::string (*)(XformType)>(&to_string));
}

std::string to_string(const OpType value) {
  switch (value) {
    case OpType::COUNT:
      return "COUNT";
    case OpType::COUNT_VALID:
      return "VALID";
    case OpType::COUNT_MISSING:
      return "MISSING";
    case OpType::MIN:
      return "MIN";
    case OpType::MAX:
      return "MAX";
    case OpType::SUM:
      return "SUM";
    case OpType::AVG:
      return "AVG";
    case OpType::VARIANCE:
      return "VARIANCE";
    case OpType::VARIANCEP:
      return "VARIANCEP";
    case OpType::STDDEV:
      return "STDDEV";
    case OpType::STDDEVP:
      return "STDDEVP";
    case OpType::FORMULA:
      return "FORMULA";
    case OpType::DISTINCT:
      return "DISTINCT";
    case OpType::COUNTDISTINCT:
      return "COUNTDISTINCT";
    case OpType::MEDIAN:
      return "MEDIAN";
    case OpType::SQDIFFSUM:
      return "SQDIFFSUM";
    case OpType::DISTINCT_HISTOGRAM:
      return "DISTINCT_HISTOGRAM";
    case OpType::TOPK:
      return "TOPK";
    case OpType::BOTTOMK:
      return "BOTTOMK";
    case OpType::NON_CLIENT_FACING_SEPARATOR:
    case OpType::MAX_OP_TYPE:
      CHECK(false);
  }

  return "";
}

int convertStringToOpTypeEnum(const std::string& val) {
  std::string uppercase = makeUpperCase(val);

  if (uppercase == to_string(OpType::COUNT)) {
    return static_cast<int>(OpType::COUNT);
  } else if (uppercase == to_string(OpType::COUNT_VALID)) {
    return static_cast<int>(OpType::COUNT_VALID);
  } else if (uppercase == to_string(OpType::COUNT_MISSING)) {
    return static_cast<int>(OpType::COUNT_MISSING);
  } else if (uppercase == to_string(OpType::MIN)) {
    return static_cast<int>(OpType::MIN);
  } else if (uppercase == to_string(OpType::MAX)) {
    return static_cast<int>(OpType::MAX);
  } else if (uppercase == to_string(OpType::SUM)) {
    return static_cast<int>(OpType::SUM);
  } else if (uppercase == to_string(OpType::AVG)) {
    return static_cast<int>(OpType::AVG);
  } else if (uppercase == "MEAN") {
    return static_cast<int>(OpType::MEAN);
  } else if (uppercase == "AVERAGE") {
    return static_cast<int>(OpType::AVERAGE);
  } else if (uppercase == to_string(OpType::VARIANCE)) {
    return static_cast<int>(OpType::VARIANCE);
  } else if (uppercase == to_string(OpType::VARIANCEP)) {
    return static_cast<int>(OpType::VARIANCEP);
  } else if (uppercase == to_string(OpType::STDDEV)) {
    return static_cast<int>(OpType::STDDEV);
  } else if (uppercase == to_string(OpType::STDDEVP)) {
    return static_cast<int>(OpType::STDDEVP);
  } else if (uppercase == to_string(OpType::FORMULA)) {
    return static_cast<int>(OpType::FORMULA);
  } else if (uppercase == to_string(OpType::DISTINCT)) {
    return static_cast<int>(OpType::DISTINCT);
  } else if (uppercase == to_string(OpType::COUNTDISTINCT)) {
    return static_cast<int>(OpType::COUNTDISTINCT);
  } else if (uppercase == to_string(OpType::MEDIAN)) {
    return static_cast<int>(OpType::MEDIAN);
  } else if (uppercase == to_string(OpType::TOPK)) {
    return static_cast<int>(OpType::TOPK);
  } else if (uppercase == to_string(OpType::BOTTOMK)) {
    return static_cast<int>(OpType::BOTTOMK);
  }

  return -1;
}

bool isAggOpType(const OpType opType) {
  switch (opType) {
    case OpType::COUNT:
    case OpType::COUNT_VALID:
    case OpType::COUNT_MISSING:
    case OpType::MIN:
    case OpType::MAX:
    case OpType::SUM:
    case OpType::AVG:
    case OpType::VARIANCE:
    case OpType::VARIANCEP:
    case OpType::STDDEV:
    case OpType::STDDEVP:
    case OpType::DISTINCT:
    case OpType::COUNTDISTINCT:
    case OpType::MEDIAN:
    case OpType::TOPK:
    case OpType::BOTTOMK:
    case OpType::SQDIFFSUM:
    case OpType::DISTINCT_HISTOGRAM:
      return true;
    case OpType::NON_CLIENT_FACING_SEPARATOR:
    case OpType::FORMULA:
    case OpType::MAX_OP_TYPE:
      return false;
  }
  return false;
}

bool isClientFacingOpType(const OpType opType) {
  return opType < OpType::NON_CLIENT_FACING_SEPARATOR;
}

std::string getAggOpsAsStr() {
  return enum_to_string<OpType>(static_cast<OpType>(0),
                                OpType::MAX_OP_TYPE,
                                static_cast<std::string (*)(OpType)>(&to_string),
                                [](const OpType val) { return isClientFacingOpType(val) && isAggOpType(val); });
}

}  // namespace QueryRenderer

std::ostream& operator<<(std::ostream& os, const QueryRenderer::XformType value) {
  os << QueryRenderer::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const QueryRenderer::OpType value) {
  os << QueryRenderer::to_string(value);
  return os;
}
