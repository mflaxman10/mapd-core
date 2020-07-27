#ifndef QUERYRENDERER_XFORMOP_H_
#define QUERYRENDERER_XFORMOP_H_

#include <GfxDriver/Drivers/GL/Resources/Types.h>
#include <unordered_set>
#include <vector>
#include "../../Interop/Types.h"
#include "../../Types.h"
#include "../../Utils/AnyDataType.h"
#include "../../Utils/CudaUtils.h"
#include "../../Utils/RapidJSONUtils.h"
#include "Enums.h"
#include "Types.h"
#ifdef HAVE_CUDA
#include <thrust/device_ptr.h>
#endif  // HAVE_CUDA

#include "QueryRenderer/Interface/DataMgr_ForwardDeclarations.h"

namespace QueryRenderer {

class XformOp {
 public:
  virtual ~XformOp() = default;

  using OpTypeContainer = std::unordered_set<std::string>;
  using DepOpInfoMap = std::unordered_map<std::string, OpTypeContainer>;
  using EvaluatedDepOpMap = std::unordered_map<std::string, OpEvaluatorShPtr>;
  using DepOpMap = std::unordered_map<std::string, XformOpShPtr>;
  using DepOpDefsMap = std::unordered_map<std::string, std::string>;

  struct EvalResult {
    bool eval_finished;
    OpEvaluatorShPtr op_eval_ptr;

    inline const AggDataList& getDataResults() const {
      CHECK(op_eval_ptr);
      return op_eval_ptr->getResults();
    }

    void reset() {
      op_eval_ptr.reset();
      eval_finished = false;
    }
  };

  template <typename T>
  struct TypedEvalResult {
    const bool eval_finished;
    const T value;
  };

  template <typename T>
  struct TypedArrayResult {
    const bool eval_finished;
    const std::vector<T> vector;
  };

  const ThrustInteropBufferMgr::LayoutAttrInfoSet& getInputs() const { return _inputs; }
  std::unordered_set<std::string> getInputAttrNames() const;

  virtual OpType getOpType() const = 0;
  virtual std::string getOpTypeAsStr() const { return to_string(getOpType()); }
  bool isVectorOp() const { return _isVector; }
  virtual SQLTypeInfo getOutputType() const = 0;
  virtual ::GfxDriver::BufferAttrType getOutputBufferAttrType() const = 0;
  virtual bool isDependentOp() const { return false; }
  virtual DepOpInfoMap getRequiredDependencyInfo() const { return {{}}; }

  virtual void setDependency(const XformOpShPtr& op) {
    CHECK(false) << "Operator: " + std::string(*this) + " doesn't support dependencies";
  }

  XformOpShPtr getDependency(const std::string& depInputAttr,
                             const std::string& depOpType) const;

  void setDependent(const XformOpWkPtr& op);

  virtual operator std::string() const;

  template <typename T,
            typename std::enable_if<std::is_arithmetic<T>::value>::type* = nullptr>
  TypedEvalResult<T> evaluateValue(const std::string& evaluatorName,
                                   ThrustInteropBufferMgr* mappedBuffers = nullptr) {
    RUNTIME_EX_ASSERT(
        !_isVector,
        std::string(*this) +
            ": Cannot evaluate to a singular value. This op results in an vector.");

    try {
      auto evalResult = evaluate(evaluatorName, mappedBuffers);
      if (!evalResult.eval_finished) {
        return {false, T(0)};
      }
      const auto& dataResults = evalResult.getDataResults();
      CHECK_EQ(dataResults.size(), 1u);
      CHECK(dataResults[0]);
      CHECK(!dataResults[0]->isVector());
      return {evalResult.eval_finished, dataResults[0]->getVal<T>()};
    } catch (OpEmptyDataError& err) {
      LOG(WARNING) << std::string(*this) << " " << err.what()
                   << " Using a value of NULL.";
    }
    return {true, getNullValue<T>()};
  }

  template <typename T,
            typename std::enable_if<std::integral_constant<
                bool,
                std::is_arithmetic<T>::value ||
                    std::is_same<std::string, typename std::remove_cv<T>::type>::value>::
                                        value>::type* = nullptr>
  TypedArrayResult<T> evaluateVector(const std::string& evaluatorName,
                                     ThrustInteropBufferMgr* mappedBuffers = nullptr) {
    RUNTIME_EX_ASSERT(
        _isVector,
        std::string(*this) +
            ": Cannot evaluate to an vector. This op results in singular value.");
    try {
      auto evalResult = evaluate(evaluatorName, mappedBuffers);
      if (!evalResult.eval_finished) {
        return {false, std::vector<T>()};
      }
      const auto& dataResults = evalResult.getDataResults();
      CHECK_EQ(dataResults.size(), 1u);
      CHECK(dataResults[0]);
      CHECK(dataResults[0]->isVector());
      return {evalResult.eval_finished, dataResults[0]->getVectorVal<T>()};
    } catch (OpEmptyDataError& err) {
      LOG(WARNING) << std::string(*this) << " " << err.what()
                   << " Using an empty vector.";
    }
    return {true, std::vector<T>()};
  }

  const EvalResult evaluate(const std::string& evaluatorName,
                            ThrustInteropBufferMgr* mappedBuffers = nullptr);

  void setDirty();
  void clearCacheWithoutPropagatingDirtyFlag();

  static void validateNumericGLType(
      const QueryDataTableShPtr& inDataPtr,
      const ThrustInteropBufferMgr::LayoutAttrInfoSet& inputs,
      const XformOp* currop);

  static inline std::string serializeOpType(const OpType op) {
    return std::to_string(static_cast<int>(op));
  }
  static std::string serializeOperatorProps(const XformOp* op);
  static std::string serializeOperatorProps(const XformOp& op);
  static std::pair<OpType, std::string> getOpTypeAndSerializeOperatorFromJSONObj(
      const JSONLocation& json_loc);
  static std::pair<OpType, std::vector<AnyDataType>> deserializeOperatorAndProps(
      const std::string& serialized_str);

 protected:
  XformOp(const XformShPtr& prntXform,
          const ThrustInteropBufferMgr::LayoutAttrInfoSet& inputs,
          const bool isArrayOp);

  XformOp(const XformShPtr& prntXform,
          const ThrustInteropBufferMgr::LayoutAttrInfo& inputinfo,
          const bool isArrayOp);

  XformOp(const XformShPtr& prntXform,
          const std::vector<ThrustInteropBufferMgr::LayoutAttrInfo>& allInputInfo,
          const bool isArrayOp);

  const XformWkPtr _prntXform;
  ThrustInteropBufferMgr::LayoutAttrInfoSet _inputs;
  EvalResult _cachedResult;
  std::unordered_map<XformOp*, XformOpWkPtr> _dependents;

  Data_Namespace::DataMgr& getDataMgr();
  const CudaMgr_Namespace::CudaMgr* getCudaMgr() const;

  const QueryRendererContext& getRenderContext() const;
  QueryRendererContext& getRenderContextNonConst();

  const EvalResult evaluateInternal(const std::string& evavluatorName,
                                    ThrustInteropBufferMgr* mappedBuffers);
  virtual const EvalResult _evaluate(const std::string& evaluatorName,
                                     ThrustInteropBufferMgr* mappedBuffers,
                                     const EvaluatedDepOpMap& dependencyResults) = 0;

  DepOpMap* _getDependencyOps(const std::string* opType = nullptr) {
    return const_cast<DepOpMap*>(
        static_cast<const XformOp&>(*this)._getDependencyOps(opType));
  }
  virtual const DepOpMap* _getDependencyOps(const std::string* opType = nullptr) const {
    return nullptr;
  }
  virtual const DepOpDefsMap* _getDepOpDefsMap() const { return nullptr; }
  virtual bool _isValidDepInput(const std::string& depInputAttr) const {
    return _inputs.find(depInputAttr) != _inputs.end();
  }

  virtual void _validateInputs() const;

 private:
  bool _dirty;
  const bool _isVector;

  bool isDirty() const;
  void _cleanupDependents();

  void _serialize(std::stringstream& ss) const;
  virtual void _serializeProps(std::stringstream& ss) const {}
  static std::vector<AnyDataType> deserializeProps(std::istringstream& ss) { return {}; }
  static void serializePropsFromJSONObj(std::stringstream& ss,
                                        const JSONLocation& json_loc) {
    // noop
  }
};

/***** specializations *****/
template <>
XformOp::TypedArrayResult<std::string> XformOp::evaluateVector<std::string>(
    const std::string& evaluatorName,
    ThrustInteropBufferMgr* mappedBuffers);
/*** specializations done **/

class XformDepOp : public XformOp {
 public:
  ~XformDepOp() override {}
  bool isDependentOp() const final { return true; }

 protected:
  XformDepOp(const XformShPtr& prntXform,
             const ThrustInteropBufferMgr::LayoutAttrInfoSet& inputs,
             const bool isArrayOp)
      : XformOp(prntXform, inputs, isArrayOp) {}

  XformDepOp(const XformShPtr& prntXform,
             const ThrustInteropBufferMgr::LayoutAttrInfo& inputinfo,
             const bool isArrayOp)
      : XformOp(prntXform, inputinfo, isArrayOp) {}

  XformDepOp(const XformShPtr& prntXform,
             const std::vector<ThrustInteropBufferMgr::LayoutAttrInfo>& allInputInfo,
             const bool isArrayOp)
      : XformOp(prntXform, allInputInfo, isArrayOp) {}

  mutable DepOpMap _dependentOps;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_XFORMOP_H_
