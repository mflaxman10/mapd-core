#pragma once

#include <memory>

namespace QueryRenderer {

class OpEmptyDataError : public std::runtime_error {
 public:
  OpEmptyDataError(const std::string& details) : std::runtime_error(details) {}
};

class BaseXform;
using XformShPtr = std::shared_ptr<BaseXform>;
using XformWkPtr = std::weak_ptr<BaseXform>;

class AggXform;
using AggXformShPtr = std::shared_ptr<AggXform>;

class XformOp;
using XformOpWkPtr = std::weak_ptr<XformOp>;
using XformOpShPtr = std::shared_ptr<XformOp>;

class AggOp;
using AggOpShPtr = std::shared_ptr<AggOp>;

class OpEvaluator;
using OpEvaluatorShPtr = std::shared_ptr<OpEvaluator>;

}  // namespace QueryRenderer
