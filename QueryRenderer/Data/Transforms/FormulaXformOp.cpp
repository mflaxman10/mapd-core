#include "FormulaXformOp.h"

namespace QueryRenderer {

namespace {

void validateParserWithDeps(FormulaOp* op,
                            const std::string& formulaStr,
                            const XformOp::DepOpMap& deps,
                            ::mup::ParserX& parser) {
  ::mup::var_maptype vmap;
  try {
    parser.SetExpr(formulaStr);
    vmap = parser.GetExprVar();
  } catch (::mup::ParserError& err) {
    THROW_RUNTIME_EX(std::string(*op) + " Could not properly compile the formula expression \"" + formulaStr +
                     "\". Error: " + err.GetMsg());
  } catch (std::exception& err) {
    CHECK(false) << err.what();
  }

  for (auto variable = vmap.begin(); variable != vmap.end(); ++variable) {
    RUNTIME_EX_ASSERT(deps.find(variable->first) != deps.end(),
                      std::string(*op) + " Could not find the variable \"" + variable->first +
                          "\" from the formula expression \"" + formulaStr + "\" in the operator's dependencies.");
  }
}

}  // namespace

FormulaOp::FormulaOp(const XformShPtr& prntXform, const std::string& formulaStr, const DepOpMap& dependencies)
    : XformDepOp(prntXform, InputMap()),
      _formulaStr(formulaStr),
      _dependencies(dependencies),
      _expParser(::mup::pckCOMMON | ::mup::pckUNIT | ::mup::pckNON_COMPLEX) {
  validateParserWithDeps(this, _formulaStr, _dependencies, _expParser);
  std::transform(
      _dependencies.begin(), _dependencies.end(), std::inserter(_depDefs, _depDefs.end()), [](const auto& item) {
        return std::make_pair(item.second->getOpType(), item.first);
      });
}

XformOp::DepOpInfoMap FormulaOp::getRequiredDependencyInfo() const {
  XformOp::DepOpInfoMap rtn;
  std::transform(_dependencies.begin(), _dependencies.end(), std::inserter(rtn, rtn.end()), [](const auto& item) {
    return std::make_pair(item.first, OpTypeContainer({item.second->getOpType()}));
  });
  return rtn;
}

void FormulaOp::setDependency(const XformOpShPtr& op) {
  THROW_RUNTIME_EX(std::string(*this) + ": Cannot explicitly set a dependency for a formula operator.");
}

AnyDataType FormulaOp::_evaluate(const BufferInfoMap& bufferInfo, const EvaluatedDepOpMap& dependencyResults) {
  CHECK_EQ(bufferInfo.size(), 0) << "Buffered formula evaulation is not yet supported.";
  CHECK_EQ(dependencyResults.size(), _dependencies.size());

  for (const auto& depResult : dependencyResults) {
    switch (depResult.second.getType()) {
      case QueryDataType::INT:
      case QueryDataType::INT64:
      case QueryDataType::UINT:
      case QueryDataType::UINT64: {
        auto val = depResult.second.getVal<int>();
        RUNTIME_EX_ASSERT(std::isfinite(val),
                          ": The result of evaluating depenency \"" + depResult.first + "\" is " +
                              (std::isinf(val) ? "infinite" : "not a number") + ".");
        _expParser.DefineConst(depResult.first, val);
      } break;
      case QueryDataType::FLOAT: {
        auto val = depResult.second.getVal<float>();
        RUNTIME_EX_ASSERT(std::isfinite(val),
                          ": The result of evaluating depenency \"" + depResult.first + "\" is " +
                              (std::isinf(val) ? "infinite" : "not a number") + ".");
        _expParser.DefineConst(depResult.first, val);
      } break;
      case QueryDataType::DOUBLE: {
        auto val = depResult.second.getVal<double>();
        RUNTIME_EX_ASSERT(std::isfinite(val),
                          ": The result of evaluating depenency \"" + depResult.first + "\" is " +
                              (std::isinf(val) ? "infinite" : "not a number") + ".");
        _expParser.DefineConst(depResult.first, val);
      } break;
      default:
        THROW_RUNTIME_EX(std::string(*this) + ": Cannot evaluate formula expression. Unsupported data type " +
                         to_string(depResult.second.getType()));
    }
  }

  AnyDataType rtn;
  try {
    _expParser.SetExpr(_formulaStr);
    auto& result = _expParser.Eval();

    auto chartype = result.GetType();
    switch (chartype) {
      case 'i': {
        auto val = result.GetInteger();
        RUNTIME_EX_ASSERT(std::isfinite(val),
                          std::string(*this) + ": The result of evaluating expression is " +
                              (std::isinf(val) ? "infinite" : "not a number") + ".");
        rtn.set(QueryDataType::INT, val);
      } break;
      case 'f': {
        auto val = result.GetFloat();
        RUNTIME_EX_ASSERT(std::isfinite(val),
                          std::string(*this) + ": The result of evaluating expression is " +
                              (std::isinf(val) ? "infinite" : "not a number") + ".");
        rtn.set(QueryDataType::DOUBLE, val);
      } break;
      default:
        THROW_RUNTIME_EX(std::string(*this) + ": Cannot convert muparserx type to valid data type. '" +
                         std::string(&chartype, 1) + "' is not supported.");
    }
  } catch (::mup::ParserError& err) {
    THROW_RUNTIME_EX(std::string(*this) + ": Could not properly execute the expression expression \"" + _formulaStr +
                     "\". Error: " + err.GetMsg());
  } catch (::Rendering::RenderError& err) {
    throw err;
  } catch (std::exception& err) {
    CHECK(false) << err.what();
  }

  return rtn;
}

}  // namespace QueryRenderer
