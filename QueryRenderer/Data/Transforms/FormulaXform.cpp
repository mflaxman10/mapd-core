#include "FormulaXform.h"
#include "FormulaXformOp.h"
#include "../../Utils/StringUtils.h"
#include <muparserx/mpParser.h>

namespace QueryRenderer {

using ::Rendering::GL::Resources::GLInterleavedBufferLayout;
using ::Rendering::GL::Resources::GLInterleavedBufferLayoutShPtr;
using ::Rendering::GL::Resources::GLBufferAttrType;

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
  ::mup::var_maptype vmap;
  try {
    p.SetExpr(exprStr);
    vmap = p.GetExprVar();
  } catch (::mup::ParserError& err) {
    THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
        _ctx->getUserWidgetIds(),
        obj,
        "Could not properly compile the expression \"" + exprStr + "\". Error: " + err.GetMsg()));
  } catch (std::exception& err) {
    CHECK(false) << err.what();
  }

  XformOp::DepOpMap depops;
  std::for_each(vmap.begin(), vmap.end(), [this, &exprProp, &prnt, &obj, &depops](const auto& item) {
    RUNTIME_EX_ASSERT(
        prnt->hasOutput(item.first),
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getUserWidgetIds(),
            obj,
            "The expression variable \"" + item.first + "\" cannot be found. The \"" + exprProp +
                "\" property is invalid. The available variable names are " + to_string(prnt->getAllOutputNames())));

    auto outputOp = prnt->getOutputOp(item.first);
    CHECK(outputOp) << "Issue with op: " << item.first;

    RUNTIME_EX_ASSERT(!outputOp->isVectorOp(),
                      RapidJSONUtils::getJsonParseErrorStr(
                          _ctx->getUserWidgetIds(),
                          obj,
                          "The expression variable \"" + item.first +
                              "\" results in an array. Arrays cannot be used in expressions. The \"" + exprProp +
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
