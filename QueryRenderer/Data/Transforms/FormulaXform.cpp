#include "FormulaXform.h"
#include <muparserx/mpParser.h>
#include "../../Utils/StringUtils.h"
#include "FormulaXformOp.h"
#include "Utils.h"

namespace QueryRenderer {

using ::GfxDriver::GL::GLBufferAttrType;
using ::GfxDriver::GL::GLInterleavedBufferLayout;
using ::GfxDriver::GL::GLInterleavedBufferLayoutShPtr;

FormulaXform::FormulaXform(const QueryRendererContextShPtr& ctx,
                           const QueryDataTableShPtr& dataPtr)
    : BaseXform(ctx, dataPtr) {}

void FormulaXform::_initialize(const XformShPtr& ptr, const JSONLocation& obj_loc) {
  _initFromJSONObj(ptr, obj_loc);
}

bool FormulaXform::hasOutput(const std::string& output) const {
  if (output == _myoutput) {
    return true;
  }

  auto prnt = dynamic_cast<BaseXform*>(_dataPtr.get());
  if (prnt) {
    return prnt->hasOutput(output);
  }
  // TODO(croot): add support for running expressions against BaseQueryDataTableJSON
  // objects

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
  // TODO(croot): add support for running expressions against BaseQueryDataTableJSON
  // objects using thrust/cuda or executing a subquery

  THROW_RUNTIME_EX("Transform " + to_string(getXformType()) + " does not have output \"" +
                   output + "\".");
  return nullptr;
}

std::set<std::string> FormulaXform::getAllOutputNames() const {
  std::set<std::string> rtn;
  auto prnt = dynamic_cast<BaseXform*>(_dataPtr.get());
  if (prnt) {
    rtn = prnt->getAllOutputNames();
  }
  // TODO(croot): add support for running expressions against BaseQueryDataTableJSON
  // objects

  rtn.insert(_myoutput);
  return rtn;
}

void FormulaXform::_initFromJSONObj(const XformShPtr& ptr, const JSONLocation& obj_loc) {
  CHECK(_dataPtr);

  RUNTIME_EX_ASSERT(
      _dataPtr->getType() == QueryDataTableType::TRANSFORMED,
      RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getRenderSession(),
          obj_loc.getValueRef(),
          "Formula transform objects only currently support expressions run against "
          "other transform data table inputs. The input data table is of type " +
              to_string(_dataPtr->getType()) + "."));

  auto prnt = dynamic_cast<BaseXform*>(_dataPtr.get());
  CHECK(prnt);

  RUNTIME_EX_ASSERT(
      prnt->getXformType() == XformType::AGGREGATE ||
          prnt->getXformType() == XformType::FORMULA,
      RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getRenderSession(),
          obj_loc.getValueRef(),
          "Formula transform objects only currently support expressions run against "
          "aggregate/formula transform inputs. The input transform table is of type " +
              to_string(prnt->getXformType()) + "."));

  const auto expr_loc = obj_loc.getMember(JSONSchema_v1::Xform::kExprProp);
  RUNTIME_EX_ASSERT(
      expr_loc.isValid() && expr_loc.isString(),
      RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getRenderSession(),
          expr_loc.isValid() ? expr_loc.getValueRef() : obj_loc.getValueRef(),
          "Formula transform object must contain an \"" +
              std::string(JSONSchema_v1::Xform::kExprProp) +
              "\" property and it must be a string."));

  const auto as_loc = obj_loc.getMember(JSONSchema_v1::Xform::kAsProp);
  RUNTIME_EX_ASSERT(as_loc.isValid() && as_loc.isString(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        _ctx->getRenderSession(),
                        as_loc.isValid() ? as_loc.getValueRef() : obj_loc.getValueRef(),
                        "Formula transform object must contain an \"" +
                            std::string(JSONSchema_v1::Xform::kAsProp) +
                            "\" property and it must be a string."));

  const auto exprStr = std::string(expr_loc.getString());
  const auto asStr = std::string(as_loc.getString());
  RUNTIME_EX_ASSERT(
      !prnt->hasOutput(asStr),
      RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getRenderSession(),
          as_loc.getValueRef(),
          "The formula transform object already has the output \"" + asStr +
              "\" specified by the \"" + std::string(JSONSchema_v1::Xform::kAsProp) +
              "\" property. A unique name must be used. The existing outputs are " +
              to_string(prnt->getAllOutputNames())));

  ::mup::ParserX p(::mup::pckCOMMON | ::mup::pckUNIT | ::mup::pckNON_COMPLEX);
  ::mup::var_maptype vmap;
  try {
    p.SetExpr(exprStr);
    vmap = p.GetExprVar();
  } catch (::mup::ParserError& err) {
    THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
        _ctx->getRenderSession(),
        expr_loc.getValueRef(),
        "Could not properly compile the expression \"" + exprStr +
            "\". Error: " + err.GetMsg()));
  } catch (std::exception& err) {
    CHECK(false) << err.what();
  }

  XformOp::DepOpMap depops;
  std::for_each(
      vmap.begin(), vmap.end(), [this, &prnt, &expr_loc, &depops](const auto& item) {
        RUNTIME_EX_ASSERT(
            prnt->hasOutput(item.first),
            RapidJSONUtils::getJsonParseErrorStr(
                _ctx->getRenderSession(),
                expr_loc.getValueRef(),
                "The expression variable \"" + item.first + "\" cannot be found. The \"" +
                    std::string(JSONSchema_v1::Xform::kExprProp) +
                    "\" property is invalid. The available variable names are " +
                    to_string(prnt->getAllOutputNames())));

        auto outputOp = prnt->getOutputOp(item.first);
        CHECK(outputOp) << "Issue with op: " << item.first;

        RUNTIME_EX_ASSERT(!outputOp->isVectorOp(),
                          RapidJSONUtils::getJsonParseErrorStr(
                              _ctx->getRenderSession(),
                              expr_loc.getValueRef(),
                              "The expression variable \"" + item.first +
                                  "\" results in an array. Arrays cannot be used in "
                                  "expressions. The \"" +
                                  std::string(JSONSchema_v1::Xform::kExprProp) +
                                  "\" property is invalid."));

        depops.insert({item.first, prnt->getOutputOp(item.first)});
      });

  _myoutput = asStr;
  _myop.reset(new FormulaXformOp(ptr, exprStr, depops));

  // TODO(croot): have a setting to switch between interleaved/sequential buffer
  // layouts?
  auto prntlayout = prnt->getOutputsDataLayout();
  auto attrinfo = prntlayout->getAllAttrInfo();
  attrinfo.emplace_back(asStr, _myop->getOutputType());
  _dataLayoutPtr.reset(new QueryDataLayout(std::move(attrinfo)));

  for (auto& depitem : depops) {
    depitem.second->setDependent(_myop);
  }
}

}  // namespace QueryRenderer
