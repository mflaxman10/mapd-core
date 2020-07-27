#ifndef QUERYRENDERER_AGGXFORMOP_H_
#define QUERYRENDERER_AGGXFORMOP_H_

#include "XformOp.h"
#include "thrust/QueryDataThrustAggregator.h"

namespace QueryRenderer {

class AggOp : public XformOp {
 public:
  ~AggOp() override = default;

  SQLTypeInfo getOutputType() const override;
  ::GfxDriver::BufferAttrType getOutputBufferAttrType() const override;

  // extracts the input attr name for aggregator ops.
  // The should all only have 1 input.
  // Primarily used as an accessor for
  struct AggInputNameExtractor {
    using result_type = std::string;

    result_type operator()(const XformOpShPtr& xformop) {
      CHECK(xformop);
      const auto& inputs = xformop->getInputs();
      CHECK_EQ(inputs.size(), 1u);
      return inputs.begin()->attr_name;
    }
  };

  ThrustInteropBufferMgr::LayoutAttrInfo getInputInfo() const {
    CHECK_EQ(_inputs.size(), 1u);
    return *(_inputs.begin());
  }

  std::string getInputAttrName() const {
    CHECK_EQ(_inputs.size(), 1u);
    return _inputs.begin()->attr_name;
  }

 protected:
  AggOp(const XformShPtr& prntXform,
        const ThrustInteropBufferMgr::LayoutAttrInfo& inputInfo,
        std::shared_ptr<std::unordered_set<std::string>>& visitedInputs,
        const bool isVectorOp)
      : XformOp(prntXform, inputInfo, isVectorOp), _visitedInputs(visitedInputs) {}

  void _validateInputBuffers();

  mutable std::shared_ptr<std::unordered_set<std::string>> _visitedInputs;
};

class AggDepOp : public AggOp {
 public:
  ~AggDepOp() override = default;
  bool isDependentOp() const final { return true; }

 protected:
  AggDepOp(const XformShPtr& prntXform,
           const ThrustInteropBufferMgr::LayoutAttrInfo& inputInfo,
           std::shared_ptr<std::unordered_set<std::string>>& visitedInputs,
           const bool isVectorOp)
      : AggOp(prntXform, inputInfo, visitedInputs, isVectorOp) {}

  mutable DepOpMap _dependentOps;
};

/*********************** COUNT operator ***********************/
class AggCountOp : public AggOp {
 public:
  using Evaluator = thrust::AggCountOpEvaluator<AggCountOp>;
  AggCountOp(const XformShPtr& prntXform,
             const ThrustInteropBufferMgr::LayoutAttrInfo& inputInfo,
             std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputInfo, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }

  ~AggCountOp() override = default;

  static OpType operatorType() { return OpType::COUNT; }
  OpType getOpType() const final { return operatorType(); }
  SQLTypeInfo getOutputType() const final { return SQLTypeInfo(kINT, true); }
  ::GfxDriver::BufferAttrType getOutputBufferAttrType() const final {
    return ::GfxDriver::BufferAttrType::kUint;
  }

 private:
  void _validateInputs() const final;
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      ThrustInteropBufferMgr* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;
};

template <>
struct OpSelector<OpType::COUNT> {
  using type = AggCountOp;
};

/*********************** VALID operator ***********************/
class AggValidOp : public AggOp {
 public:
  using Evaluator = thrust::AggCountOpEvaluator<AggValidOp>;
  AggValidOp(const XformShPtr& prntXform,
             const ThrustInteropBufferMgr::LayoutAttrInfo& inputInfo,
             std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputInfo, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggValidOp() override = default;
  static OpType operatorType() { return OpType::COUNT_VALID; }
  OpType getOpType() const final { return operatorType(); }
  SQLTypeInfo getOutputType() const final { return SQLTypeInfo(kINT, true); }
  ::GfxDriver::BufferAttrType getOutputBufferAttrType() const final {
    return ::GfxDriver::BufferAttrType::kUint;
  }

 private:
  void _validateInputs() const final;
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      ThrustInteropBufferMgr* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;
};

template <>
struct OpSelector<OpType::COUNT_VALID> {
  using type = AggValidOp;
};

/********************** MISSING operator **********************/
class AggMissingOp : public AggOp {
 public:
  using Evaluator = thrust::AggCountOpEvaluator<AggMissingOp>;
  AggMissingOp(const XformShPtr& prntXform,
               const ThrustInteropBufferMgr::LayoutAttrInfo& inputInfo,
               std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputInfo, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggMissingOp() override = default;
  static OpType operatorType() { return OpType::COUNT_MISSING; }
  OpType getOpType() const final { return operatorType(); }
  SQLTypeInfo getOutputType() const final { return SQLTypeInfo(kINT, true); }
  ::GfxDriver::BufferAttrType getOutputBufferAttrType() const final {
    return ::GfxDriver::BufferAttrType::kUint;
  }

 private:
  void _validateInputs() const final;
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      ThrustInteropBufferMgr* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;
};

template <>
struct OpSelector<OpType::COUNT_MISSING> {
  using type = AggMissingOp;
};

/************************ MIN operator ************************/
class AggMinOp : public AggOp {
 public:
  using Evaluator = thrust::AggMinMaxOpEvaluator<AggMinOp>;
  AggMinOp(const XformShPtr& prntXform,
           const ThrustInteropBufferMgr::LayoutAttrInfo& inputInfo,
           std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputInfo, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggMinOp() override = default;
  static OpType operatorType() { return OpType::MIN; }
  OpType getOpType() const final { return operatorType(); }

 private:
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      ThrustInteropBufferMgr* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;
};

template <>
struct OpSelector<OpType::MIN> {
  using type = AggMinOp;
};

/************************ MAX operator ************************/
class AggMaxOp : public AggOp {
 public:
  using Evaluator = thrust::AggMinMaxOpEvaluator<AggMaxOp>;
  AggMaxOp(const XformShPtr& prntXform,
           const ThrustInteropBufferMgr::LayoutAttrInfo& inputInfo,
           std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputInfo, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggMaxOp() override = default;
  static OpType operatorType() { return OpType::MAX; }
  OpType getOpType() const final { return operatorType(); }

 private:
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      ThrustInteropBufferMgr* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;
};

template <>
struct OpSelector<OpType::MAX> {
  using type = AggMaxOp;
};

/************************ SUM operator ************************/
class AggSumOp : public AggOp {
 public:
  using Evaluator = thrust::AggSumEvaluator;
  AggSumOp(const XformShPtr& prntXform,
           const ThrustInteropBufferMgr::LayoutAttrInfo& inputInfo,
           std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputInfo, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggSumOp() override = default;
  static OpType operatorType() { return OpType::SUM; }
  OpType getOpType() const final { return operatorType(); }

 private:
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      ThrustInteropBufferMgr* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;
};

template <>
struct OpSelector<OpType::SUM> {
  using type = AggSumOp;
};

/************************ AVG operator ************************/
class AggAvgOp : public AggDepOp {
 public:
  AggAvgOp(const XformShPtr& prntXform,
           const ThrustInteropBufferMgr::LayoutAttrInfo& inputInfo,
           std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggDepOp(prntXform, inputInfo, visitedInputs, false)
      , depoutputs(buildDependencyOutputs(inputInfo)) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggAvgOp() override = default;
  static OpType operatorType() { return OpType::AVG; }
  OpType getOpType() const final { return operatorType(); }
  SQLTypeInfo getOutputType() const final;
  ::GfxDriver::BufferAttrType getOutputBufferAttrType() const final {
    return ::GfxDriver::getFltEquivType(AggOp::getOutputBufferAttrType());
  }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

  class Evaluator : public OpEvaluator {
   public:
    OpType getOpType() const final { return operatorType(); }
    static OpEvaluatorShPtr create(const AggAvgOp* prnt_xform_op,
                                   const XformOp::EvaluatedDepOpMap& dependencyResults,
                                   const std::string& countattr,
                                   const std::string& sumattr);

   protected:
    Evaluator(const AggAvgOp* prnt_xform_op) : OpEvaluator(prnt_xform_op) {}
  };

 private:
  static DepOpDefsMap buildDependencyOutputs(
      const ThrustInteropBufferMgr::LayoutAttrInfo& inputInfo);
  const DepOpDefsMap depoutputs;

  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      ThrustInteropBufferMgr* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;

  const DepOpMap* _getDependencyOps(const std::string* opType = nullptr) const final;
  const DepOpDefsMap* _getDepOpDefsMap() const final { return &depoutputs; }
};

template <>
struct OpSelector<OpType::AVG> {
  using type = AggAvgOp;
};

/********************* SQDIFFSUM operator *********************/
class AggSqDiffSumOp : public AggDepOp {
 public:
  using Evaluator = thrust::AggSqDiffSumEvaluator;
  AggSqDiffSumOp(const XformShPtr& prntXform,
                 const ThrustInteropBufferMgr::LayoutAttrInfo& inputInfo,
                 std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggDepOp(prntXform, inputInfo, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggSqDiffSumOp() override = default;
  static OpType operatorType() { return OpType::SQDIFFSUM; }
  OpType getOpType() const final { return operatorType(); }
  SQLTypeInfo getOutputType() const final;
  ::GfxDriver::BufferAttrType getOutputBufferAttrType() const final {
    return ::GfxDriver::getFltEquivType(AggOp::getOutputBufferAttrType());
  }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

 private:
  static const DepOpDefsMap depoutputs;

  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      ThrustInteropBufferMgr* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;
  const DepOpMap* _getDependencyOps(const std::string* opType = nullptr) const final;
  const DepOpDefsMap* _getDepOpDefsMap() const final { return &depoutputs; }
};

template <>
struct OpSelector<OpType::SQDIFFSUM> {
  using type = AggSqDiffSumOp;
};

/**************** VARIANCE/VARIANCEP operator *****************/
class AggVarianceOp : public AggDepOp {
 public:
  AggVarianceOp(const XformShPtr& prntXform,
                const ThrustInteropBufferMgr::LayoutAttrInfo& inputInfo,
                std::shared_ptr<std::unordered_set<std::string>>& visitedInputs,
                const bool is_pop)
      : AggDepOp(prntXform, inputInfo, visitedInputs, false)
      , depoutputs(buildDependencyOutputs(inputInfo))
      , is_pop_(is_pop) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggVarianceOp() override = default;
  static OpType operatorType(const bool is_pop) {
    return (is_pop ? OpType::VARIANCEP : OpType::VARIANCE);
  }
  OpType getOpType() const override { return operatorType(is_pop_); }
  SQLTypeInfo getOutputType() const final;
  ::GfxDriver::BufferAttrType getOutputBufferAttrType() const final {
    return ::GfxDriver::getFltEquivType(AggOp::getOutputBufferAttrType());
  }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;
  bool isPopulation() const { return is_pop_; }

  class Evaluator : public OpEvaluator {
   public:
    OpType getOpType() const final { return operatorType(is_pop_); }
    static OpEvaluatorShPtr create(
        const AggVarianceOp* prnt_xform_op,
        const XformOp::EvaluatedDepOpMap& dependencyResults,
        const std::string& countattr,
        const std::string& sqdiffsumattr,
        // if true, calculate population variance, otherwise sample variance
        const bool is_pop);

   protected:
    Evaluator(const AggVarianceOp* prnt_xform_op)
        : OpEvaluator(prnt_xform_op), is_pop_(false) {}
    Evaluator(const AggVarianceOp* prnt_xform_op, const bool is_pop)
        : OpEvaluator(prnt_xform_op), is_pop_(is_pop) {}

   private:
    const bool is_pop_;
  };

 protected:
  static DepOpDefsMap buildDependencyOutputs(
      const ThrustInteropBufferMgr::LayoutAttrInfo& inputInfo);
  const DepOpDefsMap depoutputs;

 private:
  const XformOp::EvalResult _evaluate(
      const std::string& evaluatorName,
      ThrustInteropBufferMgr* mappedBuffers,
      const EvaluatedDepOpMap& dependencyResults) override;

  const DepOpMap* _getDependencyOps(const std::string* opType = nullptr) const final;
  const DepOpDefsMap* _getDepOpDefsMap() const final { return &depoutputs; }

  const bool is_pop_;
};

template <>
struct OpSelector<OpType::VARIANCE> {
  using type = AggVarianceOp;
};

template <>
struct OpSelector<OpType::VARIANCEP> {
  using type = AggVarianceOp;
};

/****************** STDDEV/STDDEVP operator *******************/
class AggStdDevOp : public AggDepOp {
 public:
  AggStdDevOp(const XformShPtr& prntXform,
              const ThrustInteropBufferMgr::LayoutAttrInfo& inputInfo,
              std::shared_ptr<std::unordered_set<std::string>>& visitedInputs,
              const bool is_pop)
      : AggDepOp(prntXform, inputInfo, visitedInputs, false), is_pop_(is_pop) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggStdDevOp() override = default;
  static OpType operatorType(const bool is_pop) {
    return (is_pop ? OpType::STDDEVP : OpType::STDDEV);
  }
  OpType getOpType() const override { return operatorType(is_pop_); }
  SQLTypeInfo getOutputType() const final;
  ::GfxDriver::BufferAttrType getOutputBufferAttrType() const final {
    return ::GfxDriver::getFltEquivType(AggOp::getOutputBufferAttrType());
  }
  DepOpInfoMap getRequiredDependencyInfo() const override;
  void setDependency(const XformOpShPtr& op) override;

  class Evaluator : public OpEvaluator {
   public:
    OpType getOpType() const final { return operatorType(is_pop_); }
    static OpEvaluatorShPtr create(const AggStdDevOp* op,
                                   const XformOp::EvaluatedDepOpMap& dependencyResults,
                                   const std::string& varianceattr,
                                   const bool is_pop);

   protected:
    Evaluator(const AggStdDevOp* prnt_xform_op)
        : OpEvaluator(prnt_xform_op), is_pop_(false) {}
    Evaluator(const AggStdDevOp* prnt_xform_op, const bool is_pop)
        : OpEvaluator(prnt_xform_op), is_pop_(is_pop) {}

   private:
    const bool is_pop_;
  };

 private:
  static const DepOpDefsMap depoutputs;

  const XformOp::EvalResult _evaluate(
      const std::string& evaluatorName,
      ThrustInteropBufferMgr* mappedBuffers,
      const EvaluatedDepOpMap& dependencyResults) override;

  const DepOpMap* _getDependencyOps(const std::string* opType = nullptr) const override;
  const DepOpDefsMap* _getDepOpDefsMap() const override { return &depoutputs; }

  const bool is_pop_;
};

template <>
struct OpSelector<OpType::STDDEV> {
  using type = AggStdDevOp;
};

template <>
struct OpSelector<OpType::STDDEVP> {
  using type = AggStdDevOp;
};

/********************* DISTINCT operator **********************/
class AggDistinctOp : public AggOp {
 public:
  using Evaluator = thrust::AggDistinctEvaluator;
  AggDistinctOp(const XformShPtr& prntXform,
                const ThrustInteropBufferMgr::LayoutAttrInfo& inputInfo,
                std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputInfo, visitedInputs, true) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggDistinctOp() override = default;
  static OpType operatorType() { return OpType::DISTINCT; }
  OpType getOpType() const final { return operatorType(); }

 private:
  void _validateInputs() const final;
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      ThrustInteropBufferMgr* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;
};

template <>
struct OpSelector<OpType::DISTINCT> {
  using type = AggDistinctOp;
};

/******************* COUNTDISTINCT operator *******************/
class AggCountDistinctOp : public AggDepOp {
 public:
  AggCountDistinctOp(const XformShPtr& prntXform,
                     const ThrustInteropBufferMgr::LayoutAttrInfo& inputInfo,
                     std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggDepOp(prntXform, inputInfo, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggCountDistinctOp() override = default;
  static OpType operatorType() { return OpType::COUNTDISTINCT; }

  OpType getOpType() const final { return operatorType(); }
  SQLTypeInfo getOutputType() const final { return SQLTypeInfo(kINT, true); }
  ::GfxDriver::BufferAttrType getOutputBufferAttrType() const final {
    return ::GfxDriver::BufferAttrType::kUint;
  }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

  class Evaluator : public OpEvaluator {
   public:
    OpType getOpType() const final { return operatorType(); }
    static OpEvaluatorShPtr create(const AggCountDistinctOp* prnt_xform_op,
                                   const XformOp::EvaluatedDepOpMap& dependencyResults,
                                   const std::string& distinctattr);

   protected:
    Evaluator(const AggCountDistinctOp* prnt_xform_op) : OpEvaluator(prnt_xform_op) {}
  };

 private:
  static const DepOpDefsMap depoutputs;

  void _validateInputs() const final;
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      ThrustInteropBufferMgr* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;

  const DepOpMap* _getDependencyOps(const std::string* opType = nullptr) const final;
  const DepOpDefsMap* _getDepOpDefsMap() const final { return &depoutputs; }
};

template <>
struct OpSelector<OpType::COUNTDISTINCT> {
  using type = AggCountDistinctOp;
};

/***************** DISTINCT_HISTOGRAM operator ****************/
class AggDistinctHistogramOp : public AggOp {
 public:
  using Props = thrust::AggDistinctHistogramProps;
  using Evaluator = thrust::AggDistinctHistogramEvaluator;

  AggDistinctHistogramOp(const XformShPtr& prntXform,
                         const ThrustInteropBufferMgr::LayoutAttrInfo& inputInfo,
                         std::shared_ptr<std::unordered_set<std::string>>& visitedInputs,
                         const bool approximate = Props::defaultApproximate(),
                         const size_t num_bins = Props::defaultNumBins())
      : AggOp(prntXform, inputInfo, visitedInputs, true), props_(approximate, num_bins) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggDistinctHistogramOp() override = default;
  static OpType operatorType() { return OpType::DISTINCT_HISTOGRAM; }
  OpType getOpType() const final { return operatorType(); }

  static void serializeFromProps(std::stringstream& ss, const Props& props) {
    ss << serializeOpType(operatorType());
    props.serialize(ss);
  }

 private:
  void _validateInputs() const final;
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      ThrustInteropBufferMgr* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;

  void _serializeProps(std::stringstream& ss) const final { props_.serialize(ss); }
  static std::vector<AnyDataType> deserializeProps(std::istringstream& ss) {
    return Props::deserialize(ss);
  }
  static void serializePropsFromJSONObj(std::stringstream& ss,
                                        const JSONLocation& json_loc);

  const Props props_;
  friend XformOp;  // friending XformOp to expose the
                   // deserializeProps/serializePropsFromJSONObj static functions
};

template <>
struct OpSelector<OpType::DISTINCT_HISTOGRAM> {
  using type = AggDistinctHistogramOp;
};

/******************* MEDIAN/QUANTILE operator *****************/
class AggQuantileOp : public AggDepOp {
 public:
  using Props = thrust::AggQuantileProps;
  using Evaluator = thrust::AggQuantileEvaluator;

  AggQuantileOp(
      const XformShPtr& prntXform,
      const ThrustInteropBufferMgr::LayoutAttrInfo& inputInfo,
      std::shared_ptr<std::unordered_set<std::string>>& visitedInputs,
      const uint16_t num_quantiles,
      const bool include_extrema = Props::defaultIncludeExtrema(),
      const bool approximate = AggDistinctHistogramOp::Props::defaultApproximate(),
      const size_t num_bins = AggDistinctHistogramOp::Props::defaultNumBins());

  AggQuantileOp(
      const XformShPtr& prntXform,
      const ThrustInteropBufferMgr::LayoutAttrInfo& inputInfo,
      std::shared_ptr<std::unordered_set<std::string>>& visitedInputs,
      const bool approximate = AggDistinctHistogramOp::Props::defaultApproximate(),
      const size_t num_bins = AggDistinctHistogramOp::Props::defaultNumBins());

  AggQuantileOp(const XformShPtr& prntXform,
                const ThrustInteropBufferMgr::LayoutAttrInfo& inputInfo,
                std::shared_ptr<std::unordered_set<std::string>>& visitedInputs,
                const JSONLocation& json_loc);

  ~AggQuantileOp() override = default;

  static OpType operatorType(const bool is_median) {
    return (is_median ? OpType::MEDIAN : OpType::QUANTILE);
  }
  OpType getOpType() const final { return operatorType(is_median_); }

  // NOTE: quantile is a floating-pt value to properly handle the case
  // where the quantile lands in-between two values.
  SQLTypeInfo getOutputType() const final;
  ::GfxDriver::BufferAttrType getOutputBufferAttrType() const final {
    return ::GfxDriver::getFltEquivType(AggOp::getOutputBufferAttrType());
  }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

  const Props& getProps() const { return props_; }

 private:
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      ThrustInteropBufferMgr* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;

  const DepOpMap* _getDependencyOps(const std::string* opType = nullptr) const final;
  const DepOpDefsMap* _getDepOpDefsMap() const final { return &depoutputs_; }

  void _serializeProps(std::stringstream& ss) const final { props_.serialize(ss); }
  static std::vector<AnyDataType> deserializeProps(std::istringstream& ss) {
    return Props::deserialize(ss);
  }
  static void serializePropsFromJSONObj(std::stringstream& ss,
                                        const JSONLocation& json_loc);

  const bool is_median_;
  const Props props_;
  DepOpDefsMap depoutputs_;

  friend XformOp;  // friending XformOp to expose the
                   // deserializeProps/serializePropsFromJSONObj static functions
};

template <>
struct OpSelector<OpType::MEDIAN> {
  using type = AggQuantileOp;
};

template <>
struct OpSelector<OpType::QUANTILE> {
  using type = AggQuantileOp;
};

/******************** TOPK/BOTTOMK operator *******************/
class AggTopBottomKOp : public AggDepOp {
 public:
  using Evaluator = thrust::AggTopBottomKEvaluator;
  AggTopBottomKOp(const bool ascending,
                  const uint16_t k,
                  const XformShPtr& prntXform,
                  const ThrustInteropBufferMgr::LayoutAttrInfo& inputInfo,
                  std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggDepOp(prntXform, inputInfo, visitedInputs, true), asc_(ascending), k_(k) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggTopBottomKOp() override = default;

  static OpType operatorType(const bool asc) {
    return (asc ? OpType::BOTTOMK : OpType::TOPK);
  }
  OpType getOpType() const final { return operatorType(asc_); }

  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

 private:
  static const DepOpDefsMap depoutputs;
  const bool asc_;
  const uint16_t k_;

  void _validateInputs() const final;
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      ThrustInteropBufferMgr* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;

  const DepOpMap* _getDependencyOps(const std::string* opType = nullptr) const final;
  const DepOpDefsMap* _getDepOpDefsMap() const final { return &depoutputs; }
};

template <>
struct OpSelector<OpType::TOPK> {
  using type = AggTopBottomKOp;
};

template <>
struct OpSelector<OpType::BOTTOMK> {
  using type = AggTopBottomKOp;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_AGGXFORMOP_H_
