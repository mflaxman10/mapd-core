#ifndef QUERYRENDERER_XFORMOP_H_
#define QUERYRENDERER_XFORMOP_H_

#include "Types.h"
#include "Enums.h"
#include "../../Utils/AnyDataType.h"
#include "../../Interop/Types.h"
#include "../../Interop/QueryBuffer.h"
#include "../../Utils/CudaUtils.h"
#include <Rendering/Renderer/GL/Resources/Types.h>
#include <vector>
#include <unordered_set>
#ifdef HAVE_CUDA
#include <thrust/device_ptr.h>
#endif  // HAVE_CUDA

namespace QueryRenderer {

class XformOp {
 public:
  virtual ~XformOp() {}

  struct OpTypeHash {
    size_t operator()(const OpType t) const { return static_cast<size_t>(t); }
  };
  typedef std::unordered_set<OpType, OpTypeHash> OpTypeContainer;
  typedef std::unordered_map<std::string, OpTypeContainer> DepOpInfoMap;
  typedef std::unordered_map<std::string, AnyDataType> EvaluatedDepOpMap;
  typedef std::unordered_map<std::string, XformOpShPtr> DepOpMap;
  typedef std::unordered_map<OpType, std::string, OpTypeHash> DepOpDefsMap;

  struct EvalResult {
    const bool eval_finished;
    const AnyDataType value;
  };

  template <typename T>
  struct TypedEvalResult {
    const bool eval_finished;
    const T value;
  };

  std::unordered_set<std::string> getInputAttrNames() const;

  virtual OpType getOpType() const = 0;
  virtual std::string getOpTypeAsStr() const { return to_string(getOpType()); }
  virtual bool isDependentOp() const { return false; }
  virtual DepOpInfoMap getRequiredDependencyInfo() const { return {{}}; }

  virtual void setDependency(const XformOpShPtr& op) {
    CHECK(false) << "Operator: " + std::string(*this) + " doesn't support dependencies";
  }

  XformOpShPtr getDependency(const std::string& depInputAttr, const OpType depOpType) const;

  void setDependent(const XformOpWkPtr& op);

  virtual operator std::string() const;

  template <typename T, typename std::enable_if<std::is_arithmetic<T>::value>::type* = nullptr>
  TypedEvalResult<T> evaluate(const std::string& evaluatorName, CudaMappedBuffers* mappedBuffers = nullptr) {
    auto evalResult = evaluate(evaluatorName, mappedBuffers);
    return {evalResult.eval_finished, evalResult.value.getVal<T>()};
  }

  EvalResult evaluate(const std::string& evaluatorName, CudaMappedBuffers* mappedBuffers = nullptr);

  void setDirty();

 protected:
  XformOp(const XformShPtr& prntXform, const CudaMappedBuffers::InputMap& inputs);

  XformOp(const XformShPtr& prntXform,
          const std::string& inputAttrName,
          const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout);

  XformOp(const XformShPtr& prntXform,
          const std::vector<std::string>& inputAttrNames,
          const std::vector<::Rendering::GL::Resources::GLBufferLayoutShPtr>& dataLayouts);

  const XformShPtr _prntXform;
  CudaMappedBuffers::InputMap _inputs;
  AnyDataType _cachedResult;
  std::unordered_map<XformOp*, XformOpWkPtr> _dependents;

  const CudaMgr_Namespace::CudaMgr* getCudaMgr() const;
  QueryRendererContext* getRenderContext();

  EvalResult evaluateInternal(const std::string& evavluatorName, CudaMappedBuffers* mappedBuffers);
  virtual EvalResult _evaluate(const std::string& evaluatorName,
                               CudaMappedBuffers* mappedBuffers,
                               const EvaluatedDepOpMap& dependencyResults) = 0;

  DepOpMap* _getDependencyOps(const OpType* opType = nullptr) {
    return const_cast<DepOpMap*>(static_cast<const XformOp&>(*this)._getDependencyOps(opType));
  }
  virtual const DepOpMap* _getDependencyOps(const OpType* opType = nullptr) const { return nullptr; }
  virtual const DepOpDefsMap* _getDepOpDefsMap() const { return nullptr; }
  virtual bool _isValidDepInput(const std::string& depInputAttr) const {
    return _inputs.find(depInputAttr) != _inputs.end();
  }

 private:
  bool _dirty;
  bool _eval_finished;
  bool isDirty() const;
  void _cleanupDependents();
};

class XformDepOp : public XformOp {
 public:
  virtual ~XformDepOp() {}
  bool isDependentOp() const final { return true; }

 protected:
  XformDepOp(const XformShPtr& prntXform, const CudaMappedBuffers::InputMap& inputs) : XformOp(prntXform, inputs) {}

  XformDepOp(const XformShPtr& prntXform,
             const std::string& inputAttrName,
             const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout)
      : XformOp(prntXform, inputAttrName, dataLayout) {}

  XformDepOp(const XformShPtr& prntXform,
             const std::vector<std::string>& inputAttrNames,
             const std::vector<::Rendering::GL::Resources::GLBufferLayoutShPtr>& dataLayouts)
      : XformOp(prntXform, inputAttrNames, dataLayouts) {}

  mutable DepOpMap _dependentOps;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_XFORMOP_H_
