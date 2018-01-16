#include "FormulaXform.h"
#include "FormulaXformOp.h"
#include "../../Utils/StringUtils.h"
#include <muparserx/mpParser.h>

namespace QueryRenderer {

using ::Rendering::GL::Resources::GLInterleavedBufferLayout;
using ::Rendering::GL::Resources::GLInterleavedBufferLayoutShPtr;
using ::Rendering::GL::Resources::GLBufferAttrType;

namespace {

GLBufferAttrType getGLTypeFromValueType(const ::mup::Value& val) {
  auto chartype = val.GetType();
  switch (chartype) {
    case 'i':
      return GLBufferAttrType::INT;
    case 'f':
      return GLBufferAttrType::DOUBLE;
    default:
      THROW_RUNTIME_EX("Cannot convert muparserx type to gl type. '" + std::string(&chartype, 1) +
                       "' is not supported.");
  }
  return GLBufferAttrType::INT;
}

GLBufferAttrType getHigherPriorityGLDataType(const GLBufferAttrType baseDataType,
                                             const GLBufferAttrType checkDataType) {
  if (baseDataType == checkDataType) {
    return baseDataType;
  }

  if (baseDataType == GLBufferAttrType::MAX_GL_BUFFER_ATTR_TYPE) {
    return checkDataType;
  } else if (checkDataType == GLBufferAttrType::MAX_GL_BUFFER_ATTR_TYPE) {
    return baseDataType;
  }

  switch (baseDataType) {
    case GLBufferAttrType::FLOAT:
      if (checkDataType == GLBufferAttrType::INT || checkDataType == GLBufferAttrType::UINT) {
        return GLBufferAttrType::FLOAT;
      } else {
        return GLBufferAttrType::DOUBLE;
      }
    case GLBufferAttrType::DOUBLE:
      return GLBufferAttrType::DOUBLE;
    case GLBufferAttrType::INT:
      if (checkDataType == GLBufferAttrType::UINT) {
        // if int < 0, so int64 will hold both
        return GLBufferAttrType::INT64;
      } else if (checkDataType == GLBufferAttrType::UINT64) {
        return GLBufferAttrType::DOUBLE;
      } else if (checkDataType == GLBufferAttrType::FLOAT || checkDataType == GLBufferAttrType::INT64 ||
                 checkDataType == GLBufferAttrType::DOUBLE) {
        return checkDataType;
      }
      break;
    case GLBufferAttrType::UINT:
      if (checkDataType == GLBufferAttrType::INT) {
        // if the int < 0, so int64 will hold both
        return GLBufferAttrType::INT64;
      } else if (checkDataType == GLBufferAttrType::FLOAT || checkDataType == GLBufferAttrType::INT64 ||
                 checkDataType == GLBufferAttrType::UINT64 || checkDataType == GLBufferAttrType::DOUBLE) {
        return checkDataType;
      }
      break;
    case GLBufferAttrType::INT64:
      if (checkDataType == GLBufferAttrType::INT || checkDataType == GLBufferAttrType::UINT) {
        return GLBufferAttrType::INT64;
      } else if (checkDataType == GLBufferAttrType::FLOAT || checkDataType == GLBufferAttrType::DOUBLE) {
        return GLBufferAttrType::DOUBLE;
      } else if (checkDataType == GLBufferAttrType::UINT64) {
        return GLBufferAttrType::DOUBLE;
      }
      break;
    case GLBufferAttrType::UINT64:
      if (checkDataType == GLBufferAttrType::INT) {
        return GLBufferAttrType::DOUBLE;
      } else if (checkDataType == GLBufferAttrType::UINT) {
        return GLBufferAttrType::UINT64;
      } else if (checkDataType == GLBufferAttrType::FLOAT || checkDataType == GLBufferAttrType::DOUBLE) {
        return GLBufferAttrType::DOUBLE;
      } else if (checkDataType == GLBufferAttrType::INT64) {
        return GLBufferAttrType::DOUBLE;
      }
      break;

    default:
      break;
  }

  THROW_RUNTIME_EX("Determining the higher priority type between " + to_string(baseDataType) + " and " +
                   to_string(checkDataType) + " is unsupported");
  return baseDataType;
}

}  // namespace

FormulaXform::FormulaXform(const QueryRendererContextShPtr& ctx, const QueryDataTableShPtr& dataPtr)
    : BaseXform(ctx, dataPtr) {}

void FormulaXform::_initialize(const XformShPtr& ptr, const rapidjson::Value& obj, const rapidjson::Pointer& objPath) {
  _initFromJSONObj(ptr, obj, objPath);
}

bool FormulaXform::hasOutput(const std::string& output) const {
  if (output == _myoutput) {
    return true;
  }

  auto prnt = dynamic_cast<BaseXform*>(_dataPtr.get());
  if (prnt) {
    return prnt->hasOutput(output);
  }
  // TODO(croot): add support for running expressions against BaseQueryDataTableJSON objects

  return false;
}

const XformOpShPtr FormulaXform::getOutputOp(const std::string& output) const {
  if (output == _myoutput) {
    return _myop;
  }

  auto prnt = dynamic_cast<BaseXform*>(_dataPtr.get());
  if (prnt) {
    return prnt->getOutputOp(output);
  }
  // TODO(croot): add support for running expressions against BaseQueryDataTableJSON objects
  // using thrust/cuda or executing a subquery

  THROW_RUNTIME_EX(std::string(*this) + ": Transform does not have output \"" + output + "\".");
  return nullptr;
}

std::set<std::string> FormulaXform::getAllOutputNames() const {
  std::set<std::string> rtn;
  auto prnt = dynamic_cast<BaseXform*>(_dataPtr.get());
  if (prnt) {
    rtn = prnt->getAllOutputNames();
  }
  // TODO(croot): add support for running expressions against BaseQueryDataTableJSON objects

  rtn.insert(_myoutput);
  return rtn;
}

FormulaXform::operator std::string() const {
  std::vector<std::string> outputstrs;
  auto outputs = getAllOutputNames();
  std::transform(
      outputs.begin(), outputs.end(), std::back_inserter(outputstrs), [](const auto& output) { return output; });
  return "[" + _printInfo() + ", outputs: " + to_string(outputstrs) + "]";
}

void FormulaXform::_initFromJSONObj(const XformShPtr& ptr,
                                    const rapidjson::Value& obj,
                                    const rapidjson::Pointer& objPath) {
  CHECK(_dataPtr);

  RUNTIME_EX_ASSERT(
      _dataPtr->getType() == QueryDataTableType::TRANSFORMED,
      RapidJSONUtils::getJsonParseErrorStr(_ctx->getUserWidgetIds(),
                                           obj,
                                           "Formula transform objects only currently support expressions run against "
                                           "other transform data table inputs. The input data table is of type " +
                                               to_string(_dataPtr->getType()) + "."));

  auto prnt = dynamic_cast<BaseXform*>(_dataPtr.get());
  CHECK(prnt);

  RUNTIME_EX_ASSERT(
      prnt->getXformType() == XformType::AGGREGATE || prnt->getXformType() == XformType::FORMULA,
      RapidJSONUtils::getJsonParseErrorStr(_ctx->getUserWidgetIds(),
                                           obj,
                                           "Formula transform objects only currently support expressions run against "
                                           "aggregate/formula transform inputs. The input transform table is of type " +
                                               to_string(prnt->getXformType()) + "."));

  rapidjson::Value::ConstMemberIterator exprItr, asItr;
  const std::string exprProp = "expr", asProp = "as";

  RUNTIME_EX_ASSERT((exprItr = obj.FindMember(exprProp.c_str())) != obj.MemberEnd() && exprItr->value.IsString(),
                    RapidJSONUtils::getJsonParseErrorStr(_ctx->getUserWidgetIds(),
                                                         obj,
                                                         "Formula transform object must contain an \"" + exprProp +
                                                             "\" property and it must be a string."));

  RUNTIME_EX_ASSERT((asItr = obj.FindMember(asProp.c_str())) != obj.MemberEnd() && asItr->value.IsString(),
                    RapidJSONUtils::getJsonParseErrorStr(_ctx->getUserWidgetIds(),
                                                         obj,
                                                         "Formula transform object must contain an \"" + asProp +
                                                             "\" property and it must be a string."));

  const auto &exprStr = std::string(exprItr->value.GetString()), &asStr = std::string(asItr->value.GetString());

  RUNTIME_EX_ASSERT(!prnt->hasOutput(asStr),
                    RapidJSONUtils::getJsonParseErrorStr(
                        _ctx->getUserWidgetIds(),
                        obj,
                        "The formula transform object already has the output \"" + asStr + "\" specified by the \"" +
                            asProp + "\" property. A unique name must be used. The existing outputs are " +
                            to_string(prnt->getAllOutputNames())));

  ::mup::ParserX p(::mup::pckCOMMON | ::mup::pckUNIT | ::mup::pckNON_COMPLEX);
  ::mup::var_maptype vmap, cmap;
  try {
    p.SetExpr(exprStr);
    vmap = p.GetExprVar();
    cmap = p.GetConst();
  } catch (::mup::ParserError& err) {
    THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
        _ctx->getUserWidgetIds(),
        obj,
        "Could not properly compile the expression \"" + exprStr + "\". Error: " + err.GetMsg()));
  } catch (std::exception& err) {
    CHECK(false) << err.what();
  }

  // TODO(croot): iterating through the types used in the expressions to get a guess
  // of what the output type would be, but this is not accurate.
  // For instance, an int / int should probably be a float, unless we require for
  // casting in the expression, which muparserx can do.
  // Nevertheless, without a way to have a callback called with the arguments used for each
  // function, we can't make determinations like this, so getting the types from the
  // variables and constants in the expression is currently the best way without
  // fully evaluating the expression. We don't want to do that tho because
  // we want evaluation to be lazy
  auto starttype = GLBufferAttrType::MAX_GL_BUFFER_ATTR_TYPE;
  XformOp::DepOpMap depops;
  std::for_each(vmap.begin(), vmap.end(), [this, &exprProp, &prnt, &obj, &starttype, &depops](const auto& item) {
    RUNTIME_EX_ASSERT(
        prnt->hasOutput(item.first),
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getUserWidgetIds(),
            obj,
            "The expression variable \"" + item.first + "\" cannot be found. The \"" + exprProp +
                "\" property is invalid. The available variable names are " + to_string(prnt->getAllOutputNames())));

    starttype = getHigherPriorityGLDataType(starttype, prnt->getAttributeGLType(item.first));
    depops.insert({item.first, prnt->getOutputOp(item.first)});
  });

  std::for_each(cmap.begin(), cmap.end(), [this, &starttype](const auto& item) {
    auto val = (::mup::Value&)(*(item.second));
    starttype = getHigherPriorityGLDataType(starttype, getGLTypeFromValueType(val));
  });

  // TODO(croot): have a setting to switch between interleaved/sequential buffer
  // layouts?
  auto prntlayout = prnt->getOutputsGLDataLayout();
  auto interleavelayout = dynamic_cast<const GLInterleavedBufferLayout*>(prntlayout.get());
  GLInterleavedBufferLayoutShPtr dataLayoutPtr(new GLInterleavedBufferLayout(*interleavelayout));
  dataLayoutPtr->addAttribute(asStr, starttype);
  _dataLayoutPtr = dataLayoutPtr;

  _myoutput = asStr;
  _myop.reset(new FormulaOp(ptr, exprStr, depops));
  for (auto& depitem : depops) {
    depitem.second->setDependent(_myop);
  }
}

}  // namespace QueryRenderer
