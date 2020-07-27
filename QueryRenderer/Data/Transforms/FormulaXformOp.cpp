#include "FormulaXformOp.h"
#include <muparserx/mpParser.h>
#include "../../QueryDataLayout.h"
#include "../../Utils/NumericUtils.h"
#include "../Utils.h"
#include "BaseXform.h"

using ::GfxDriver::BufferAttrType;

namespace QueryRenderer {

namespace {

void validateParserWithDeps(FormulaXformOp* op,
                            const std::string& formulaStr,
                            const XformOp::DepOpMap& deps,
                            ::mup::ParserX& parser) {
  ::mup::var_maptype vmap;
  try {
    parser.SetExpr(formulaStr);
    vmap = parser.GetExprVar();
  } catch (::mup::ParserError& err) {
    THROW_RUNTIME_EX(std::string(*op) +
                     " Could not properly compile the formula expression \"" +
                     formulaStr + "\". Error: " + err.GetMsg());
  } catch (std::exception& err) {
    CHECK(false) << err.what();
  }

  for (auto variable = vmap.begin(); variable != vmap.end(); ++variable) {
    RUNTIME_EX_ASSERT(deps.find(variable->first) != deps.end(),
                      std::string(*op) + " Could not find the variable \"" +
                          variable->first + "\" from the formula expression \"" +
                          formulaStr + "\" in the operator's dependencies.");
  }
}

BufferAttrType getHigherPriorityGLDataType(const BufferAttrType baseDataType,
                                           const BufferAttrType checkDataType) {
  if (baseDataType == checkDataType) {
    return baseDataType;
  }

  if (baseDataType == BufferAttrType::kCOUNT) {
    return checkDataType;
  } else if (checkDataType == BufferAttrType::kCOUNT) {
    return baseDataType;
  }

  switch (baseDataType) {
    case BufferAttrType::kFloat:
      if (checkDataType == BufferAttrType::kInt ||
          checkDataType == BufferAttrType::kUint) {
        return BufferAttrType::kFloat;
      } else {
        return BufferAttrType::kDouble;
      }
    case BufferAttrType::kDouble:
      return BufferAttrType::kDouble;
    case BufferAttrType::kInt:
      if (checkDataType == BufferAttrType::kUint) {
        // if int < 0, so int64 will hold both
        return BufferAttrType::kInt64;
      } else if (checkDataType == BufferAttrType::kUint64) {
        return BufferAttrType::kDouble;
      } else if (checkDataType == BufferAttrType::kFloat ||
                 checkDataType == BufferAttrType::kInt64 ||
                 checkDataType == BufferAttrType::kDouble) {
        return checkDataType;
      }
      break;
    case BufferAttrType::kUint:
      if (checkDataType == BufferAttrType::kInt) {
        // if the int < 0, so int64 will hold both
        return BufferAttrType::kInt64;
      } else if (checkDataType == BufferAttrType::kFloat ||
                 checkDataType == BufferAttrType::kInt64 ||
                 checkDataType == BufferAttrType::kUint64 ||
                 checkDataType == BufferAttrType::kDouble) {
        return checkDataType;
      }
      break;
    case BufferAttrType::kInt64:
      if (checkDataType == BufferAttrType::kInt ||
          checkDataType == BufferAttrType::kUint) {
        return BufferAttrType::kInt64;
      } else if (checkDataType == BufferAttrType::kFloat ||
                 checkDataType == BufferAttrType::kDouble) {
        return BufferAttrType::kDouble;
      } else if (checkDataType == BufferAttrType::kUint64) {
        return BufferAttrType::kDouble;
      }
      break;
    case BufferAttrType::kUint64:
      if (checkDataType == BufferAttrType::kInt) {
        return BufferAttrType::kDouble;
      } else if (checkDataType == BufferAttrType::kUint) {
        return BufferAttrType::kUint64;
      } else if (checkDataType == BufferAttrType::kFloat ||
                 checkDataType == BufferAttrType::kDouble) {
        return BufferAttrType::kDouble;
      } else if (checkDataType == BufferAttrType::kInt64) {
        return BufferAttrType::kDouble;
      }
      break;

    default:
      break;
  }

  THROW_RUNTIME_EX("Determining the higher priority type between " +
                   to_string_gl_enum(baseDataType) + " and " +
                   to_string_gl_enum(checkDataType) + " is unsupported");
  return baseDataType;
}

BufferAttrType getGLTypeFromValueType(const ::mup::Value& val) {
  auto chartype = val.GetType();
  switch (chartype) {
    case 'i':
      return BufferAttrType::kInt;
    case 'f':
      return BufferAttrType::kDouble;
    default:
      THROW_RUNTIME_EX("Cannot convert muparserx type to gl type. '" +
                       std::string(&chartype, 1) + "' is not supported.");
  }
  return BufferAttrType::kInt;
}

}  // namespace

FormulaXformOp::FormulaXformOp(const XformShPtr& prntXform,
                               const std::string& formulaStr,
                               const DepOpMap& dependencies)
    : XformDepOp(prntXform, ThrustInteropBufferMgr::LayoutAttrInfoSet(), false)
    , _formulaStr(formulaStr)
    , _dependencies(dependencies)
    , _cachedOutputType(BufferAttrType::kCOUNT) {
  _validateInputs();
  ::mup::ParserX expParser(::mup::pckCOMMON | ::mup::pckUNIT | ::mup::pckNON_COMPLEX);
  validateParserWithDeps(this, _formulaStr, _dependencies, expParser);
  std::transform(_dependencies.begin(),
                 _dependencies.end(),
                 std::inserter(_depDefs, _depDefs.end()),
                 [](const auto& item) {
                   return std::make_pair(
                       XformOp::serializeOperatorProps(item.second.get()), item.first);
                 });
}

XformOp::DepOpInfoMap FormulaXformOp::getRequiredDependencyInfo() const {
  XformOp::DepOpInfoMap rtn;
  std::transform(
      _dependencies.begin(),
      _dependencies.end(),
      std::inserter(rtn, rtn.end()),
      [](const auto& item) {
        return std::make_pair(
            item.first,
            OpTypeContainer({XformOp::serializeOperatorProps(item.second.get())}));
      });
  return rtn;
}

void FormulaXformOp::setDependency(const XformOpShPtr& op) {
  THROW_RUNTIME_EX(std::string(*this) +
                   ": Cannot explicitly set a dependency for a formula operator.");
}

SQLTypeInfo FormulaXformOp::getOutputType() const {
  return QueryDataLayout::render_type_to_sql_type(getOutputBufferAttrType());
}

BufferAttrType FormulaXformOp::getOutputBufferAttrType() const {
  if (_cachedOutputType == BufferAttrType::kCOUNT) {
    ::mup::ParserX p(::mup::pckCOMMON | ::mup::pckUNIT | ::mup::pckNON_COMPLEX);
    ::mup::var_maptype vmap, cmap;
    try {
      p.SetExpr(_formulaStr);
      vmap = p.GetExprVar();
      cmap = p.GetConst();
    } catch (::mup::ParserError& err) {
      THROW_RUNTIME_EX("Could not properly compile the expression \"" + _formulaStr +
                       "\". Error: " + err.GetMsg());
    } catch (std::exception& err) {
      CHECK(false) << err.what();
    }

    // TODO(croot): iterating through the types used in the expressions to get a guess
    // of what the output type would be, but this is not accurate.
    // For instance, an int / int should probably be a float, unless we require for
    // casting in the expression, which muparserx can do.
    // Nevertheless, without a way to have a callback called with the arguments used for
    // each function, we can't make determinations like this, so getting the types from
    // the variables and constants in the expression is currently the best way without
    // fully evaluating the expression. We don't want to do that tho because
    // we want evaluation to be lazy
    XformOp::DepOpMap depops;
    const auto prntXform = _prntXform.lock();
    CHECK(prntXform);
    std::for_each(vmap.begin(), vmap.end(), [this, &prntXform](const auto& item) {
      const auto opPtr = prntXform->getOutputOp(item.first);
      CHECK(opPtr) << "couldn't find op \"" << item.first << "\"";
      _cachedOutputType = getHigherPriorityGLDataType(_cachedOutputType,
                                                      opPtr->getOutputBufferAttrType());
    });

    std::for_each(cmap.begin(), cmap.end(), [this](const auto& item) {
      auto val = (::mup::Value&)(*(item.second));
      _cachedOutputType =
          getHigherPriorityGLDataType(_cachedOutputType, getGLTypeFromValueType(val));
    });
  }

  return _cachedOutputType;
}

OpEvaluatorShPtr FormulaXformOp::Evaluator::create(
    const FormulaXformOp* prnt_xform_op,
    const XformOp::EvaluatedDepOpMap& dependencyResults,
    const std::string& formulaStr) {
  std::shared_ptr<Evaluator> evalop(new Evaluator(prnt_xform_op));
  ::mup::ParserX expParser(::mup::pckCOMMON | ::mup::pckUNIT | ::mup::pckNON_COMPLEX);
  bool has_null = false;
  for (const auto& depResult : dependencyResults) {
    auto depDataResults = depResult.second->getResults();
    CHECK_EQ(depDataResults.size(), 1u);
    CHECK(depDataResults[0]);
    const auto datatype = depDataResults[0]->getType();
    switch (datatype) {
      case QueryDataType::INT:
      case QueryDataType::INT64:
      case QueryDataType::UINT:
      case QueryDataType::UINT64: {
        const auto val = depDataResults[0]->getVal<int64_t>();
        if (isNullValue(val)) {
          has_null = true;
        } else if (!std::isfinite(val)) {
          throw std::runtime_error("The result of evaluating dependency \"" +
                                   depResult.first + "\" is " +
                                   (std::isinf(val) ? "infinite" : "not a number") + ".");
        }
        expParser.DefineConst(depResult.first, val);
        break;
      }
      case QueryDataType::FLOAT: {
        auto val = depDataResults[0]->getVal<float>();
        if (isNullValue(val)) {
          has_null = true;
        } else if (!std::isfinite(val)) {
          throw std::runtime_error("The result of evaluating dependency \"" +
                                   depResult.first + "\" is " +
                                   (std::isinf(val) ? "infinite" : "not a number") + ".");
        }
        expParser.DefineConst(depResult.first, val);
        break;
      }
      case QueryDataType::DOUBLE: {
        auto val = depDataResults[0]->getVal<double>();
        if (isNullValue(val)) {
          has_null = true;
        } else if (!std::isfinite(val)) {
          throw std::runtime_error("The result of evaluating dependency \"" +
                                   depResult.first + "\" is " +
                                   (std::isinf(val) ? "infinite" : "not a number") + ".");
        }
        expParser.DefineConst(depResult.first, val);
        break;
      }
      default:
        throw std::runtime_error(
            "Cannot evaluate formula expression. Unsupported data type " +
            to_string(depDataResults[0]->getType()));
    }
  }

  try {
    expParser.SetExpr(formulaStr);
    auto& result = expParser.Eval();

    auto chartype = result.GetType();
    switch (chartype) {
      case 'i': {
        auto val = result.GetInteger();
        if (!std::isfinite(val)) {
          throw std::runtime_error(
              "The result of evaluating expression is " +
              std::string(std::isinf(val) ? "infinite" : "not a number") + ".");
        }
        evalop->results_ = {std::make_shared<AnyDataType>(
            QueryDataType::INT64, has_null ? getNullValue<int64_t>() : val)};
        break;
      }
      case 'f': {
        auto val = result.GetFloat();
        if (!std::isfinite(val)) {
          throw std::runtime_error(
              "The result of evaluating expression is " +
              std::string(std::isinf(val) ? "infinite" : "not a number") + ".");
        }
        evalop->results_ = {std::make_shared<AnyDataType>(
            QueryDataType::DOUBLE, has_null ? getNullValue<double>() : val)};
        break;
      }
      default:
        throw std::runtime_error("Cannot convert muparserx type to valid data type. '" +
                                 std::string(&chartype, 1) + "' is not supported.");
    }
  } catch (::mup::ParserError& err) {
    throw std::runtime_error(
        "Could not properly execute the expression expression. Error: " + err.GetMsg() +
        "." + (has_null ? " FWIW a null is found in the expression." : ""));
  } catch (std::runtime_error& err) {
    throw err;
  } catch (std::exception& err) {
    CHECK(false) << err.what() << " has_null:" << has_null;
  }
  return evalop;
}

const XformOp::EvalResult FormulaXformOp::_evaluate(
    const std::string& evaluatorName,
    ThrustInteropBufferMgr* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
  CHECK_EQ(dependencyResults.size(), _dependencies.size());
  try {
    return {true, Evaluator::create(this, dependencyResults, _formulaStr)};
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) +
                     ": Got an error during operator evaluation: " + err.what());
  }
  return {true, nullptr};
}

}  // namespace QueryRenderer
