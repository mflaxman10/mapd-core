#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/thrust/QueryDataThrustAggregator.h"
#include "QueryRenderer/Data/Transforms/XformOp.h"

namespace QueryRenderer {

class AggOp : public XformOp {
 public:
  using VisitedInputsSetShPtr = std::shared_ptr<std::unordered_set<std::string>>;

  ~AggOp() override = default;

  SQLTypeInfo getOutputType() const override;
  gfx::BufferAttrType getOutputBufferAttrType() const override;

  // extracts the input attr name for aggregator ops.
  // The should all only have 1 input.
  // Primarily used as an accessor for
  struct AggInputNameExtractor {
    using result_type = std::string;

    result_type operator()(const XformOpShPtr& xform_op) {
      CHECK(xform_op);
      auto const& inputs = xform_op->getInputs();
      CHECK_EQ(inputs.size(), 1u);
      return inputs.begin()->attr_name;
    }
  };

  LayoutAttrInfo getInputInfo() const {
    CHECK_EQ(inputs_.size(), 1u);
    return *(inputs_.begin());
  }

  std::string getInputAttrName() const {
    CHECK_EQ(inputs_.size(), 1u);
    return inputs_.begin()->attr_name;
  }

 protected:
  AggOp(const XformShPtr& parent_xform,
        const LayoutAttrInfo& input_info,
        const VisitedInputsSetShPtr& visited_inputs,
        const bool is_vector_op)
      : XformOp(parent_xform, input_info, is_vector_op)
      , visited_inputs_{visited_inputs} {}

  void validateInputBuffers();

  mutable VisitedInputsSetShPtr visited_inputs_;
};

class AggDepOp : public AggOp {
 public:
  ~AggDepOp() override = default;
  bool isDependentOp() const final { return true; }

 protected:
  AggDepOp(const XformShPtr& parent_xform,
           const LayoutAttrInfo& input_info,
           const VisitedInputsSetShPtr& visited_inputs,
           const bool is_vector_op)
      : AggOp(parent_xform, input_info, visited_inputs, is_vector_op) {}

  mutable DepOpMap dependent_ops_;
};

/*********************** COUNT operator ***********************/
class AggCountOp : public AggOp {
 public:
  using Evaluator = AggCountOpEvaluator<AggCountOp>;
  AggCountOp(const XformShPtr& parent_xform,
             const LayoutAttrInfo& input_info,
             const VisitedInputsSetShPtr& visited_inputs)
      : AggOp(parent_xform, input_info, visited_inputs, false) {
    validateInputs();
    validateInputBuffers();
  }

  ~AggCountOp() override = default;

  static OpType operatorType() { return OpType::kCount; }
  OpType getOpType() const final { return operatorType(); }
  SQLTypeInfo getOutputType() const final { return SQLTypeInfo(kINT, true); }
  gfx::BufferAttrType getOutputBufferAttrType() const final {
    return gfx::BufferAttrType::kUint;
  }

 private:
  void validateInputs() const final;
  const XformOp::EvalResult evaluateOp(const std::string& evaluator_name,
                                       InteropBufferMgr* mapped_buffers,
                                       const EvaluatedDepOpMap& dependency_results) final;
};

template <>
struct OpSelector<OpType::kCount> {
  using type = AggCountOp;
};

/*********************** VALID operator ***********************/
class AggValidOp : public AggOp {
 public:
  using Evaluator = AggCountOpEvaluator<AggValidOp>;
  AggValidOp(const XformShPtr& parent_xform,
             const LayoutAttrInfo& input_info,
             const VisitedInputsSetShPtr& visited_inputs)
      : AggOp(parent_xform, input_info, visited_inputs, false) {
    validateInputs();
    validateInputBuffers();
  }
  ~AggValidOp() override = default;
  static OpType operatorType() { return OpType::kCountValid; }
  OpType getOpType() const final { return operatorType(); }
  SQLTypeInfo getOutputType() const final { return SQLTypeInfo(kINT, true); }
  gfx::BufferAttrType getOutputBufferAttrType() const final {
    return gfx::BufferAttrType::kUint;
  }

 private:
  void validateInputs() const final;
  const XformOp::EvalResult evaluateOp(const std::string& evaluator_name,
                                       InteropBufferMgr* mapped_buffers,
                                       const EvaluatedDepOpMap& dependency_results) final;
};

template <>
struct OpSelector<OpType::kCountValid> {
  using type = AggValidOp;
};

/********************** MISSING operator **********************/
class AggMissingOp : public AggOp {
 public:
  using Evaluator = AggCountOpEvaluator<AggMissingOp>;
  AggMissingOp(const XformShPtr& parent_xform,
               const LayoutAttrInfo& input_info,
               const VisitedInputsSetShPtr& visited_inputs)
      : AggOp(parent_xform, input_info, visited_inputs, false) {
    validateInputs();
    validateInputBuffers();
  }
  ~AggMissingOp() override = default;
  static OpType operatorType() { return OpType::kCountMissing; }
  OpType getOpType() const final { return operatorType(); }
  SQLTypeInfo getOutputType() const final { return SQLTypeInfo(kINT, true); }
  gfx::BufferAttrType getOutputBufferAttrType() const final {
    return gfx::BufferAttrType::kUint;
  }

 private:
  void validateInputs() const final;
  const XformOp::EvalResult evaluateOp(const std::string& evaluator_name,
                                       InteropBufferMgr* mapped_buffers,
                                       const EvaluatedDepOpMap& dependency_results) final;
};

template <>
struct OpSelector<OpType::kCountMissing> {
  using type = AggMissingOp;
};

/************************ MIN operator ************************/
class AggMinOp : public AggOp {
 public:
  using Evaluator = AggMinMaxOpEvaluator<AggMinOp>;
  AggMinOp(const XformShPtr& parent_xform,
           const LayoutAttrInfo& input_info,
           const VisitedInputsSetShPtr& visited_inputs)
      : AggOp(parent_xform, input_info, visited_inputs, false) {
    validateInputs();
    validateInputBuffers();
  }
  ~AggMinOp() override = default;
  static OpType operatorType() { return OpType::kMin; }
  OpType getOpType() const final { return operatorType(); }

 private:
  const XformOp::EvalResult evaluateOp(const std::string& evaluator_name,
                                       InteropBufferMgr* mapped_buffers,
                                       const EvaluatedDepOpMap& dependency_results) final;
};

template <>
struct OpSelector<OpType::kMin> {
  using type = AggMinOp;
};

/************************ MAX operator ************************/
class AggMaxOp : public AggOp {
 public:
  using Evaluator = AggMinMaxOpEvaluator<AggMaxOp>;
  AggMaxOp(const XformShPtr& parent_xform,
           const LayoutAttrInfo& input_info,
           const VisitedInputsSetShPtr& visited_inputs)
      : AggOp(parent_xform, input_info, visited_inputs, false) {
    validateInputs();
    validateInputBuffers();
  }
  ~AggMaxOp() override = default;
  static OpType operatorType() { return OpType::kMax; }
  OpType getOpType() const final { return operatorType(); }

 private:
  const XformOp::EvalResult evaluateOp(const std::string& evaluator_name,
                                       InteropBufferMgr* mapped_buffers,
                                       const EvaluatedDepOpMap& dependency_results) final;
};

template <>
struct OpSelector<OpType::kMax> {
  using type = AggMaxOp;
};

/************************ SUM operator ************************/
class AggSumOp : public AggOp {
 public:
  using Evaluator = AggSumEvaluator;
  AggSumOp(const XformShPtr& parent_xform,
           const LayoutAttrInfo& input_info,
           const VisitedInputsSetShPtr& visited_inputs)
      : AggOp(parent_xform, input_info, visited_inputs, false) {
    validateInputs();
    validateInputBuffers();
  }
  ~AggSumOp() override = default;
  static OpType operatorType() { return OpType::kSum; }
  OpType getOpType() const final { return operatorType(); }

 private:
  const XformOp::EvalResult evaluateOp(const std::string& evaluator_name,
                                       InteropBufferMgr* mapped_buffers,
                                       const EvaluatedDepOpMap& dependency_results) final;
};

template <>
struct OpSelector<OpType::kSum> {
  using type = AggSumOp;
};

/************************ AVG operator ************************/
class AggAvgOp : public AggDepOp {
 public:
  AggAvgOp(const XformShPtr& parent_xform,
           const LayoutAttrInfo& input_info,
           const VisitedInputsSetShPtr& visited_inputs)
      : AggDepOp(parent_xform, input_info, visited_inputs, false)
      , dep_outputs(buildDependencyOutputs(input_info)) {
    validateInputs();
    validateInputBuffers();
  }
  ~AggAvgOp() override = default;
  static OpType operatorType() { return OpType::kAvg; }
  OpType getOpType() const final { return operatorType(); }
  SQLTypeInfo getOutputType() const final;
  gfx::BufferAttrType getOutputBufferAttrType() const final {
    return gfx::getFloatEquivalentType(AggOp::getOutputBufferAttrType());
  }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

  class Evaluator : public OpEvaluator {
   public:
    explicit Evaluator(const AggAvgOp* parent_xform_op) : OpEvaluator(parent_xform_op) {}
    OpType getOpType() const final { return operatorType(); }
    static OpEvaluatorShPtr create(const AggAvgOp* parent_xform_op,
                                   const XformOp::EvaluatedDepOpMap& dependency_results,
                                   const std::string& count_attr,
                                   const std::string& sum_attr);
  };

 private:
  static DepOpDefsMap buildDependencyOutputs(const LayoutAttrInfo& input_info);
  const DepOpDefsMap dep_outputs;

  const XformOp::EvalResult evaluateOp(const std::string& evaluator_name,
                                       InteropBufferMgr* mapped_buffers,
                                       const EvaluatedDepOpMap& dependency_results) final;

  const DepOpMap* getDependencyOps(const std::string* op_type = nullptr) const final;
  const DepOpDefsMap* getDepOpDefsMap() const final { return &dep_outputs; }
};

template <>
struct OpSelector<OpType::kAvg> {
  using type = AggAvgOp;
};

/********************* SQDIFFSUM operator *********************/
class AggSqDiffSumOp : public AggDepOp {
 public:
  using Evaluator = AggSqDiffSumEvaluator;
  AggSqDiffSumOp(const XformShPtr& parent_xform,
                 const LayoutAttrInfo& input_info,
                 const VisitedInputsSetShPtr& visited_inputs)
      : AggDepOp(parent_xform, input_info, visited_inputs, false) {
    validateInputs();
    validateInputBuffers();
  }
  ~AggSqDiffSumOp() override = default;
  static OpType operatorType() { return OpType::kSQDiffSum; }
  OpType getOpType() const final { return operatorType(); }
  SQLTypeInfo getOutputType() const final;
  gfx::BufferAttrType getOutputBufferAttrType() const final {
    return gfx::getFloatEquivalentType(AggOp::getOutputBufferAttrType());
  }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

 private:
  static const DepOpDefsMap dep_outputs;

  const XformOp::EvalResult evaluateOp(const std::string& evaluator_name,
                                       InteropBufferMgr* mapped_buffers,
                                       const EvaluatedDepOpMap& dependency_results) final;
  const DepOpMap* getDependencyOps(const std::string* op_type = nullptr) const final;
  const DepOpDefsMap* getDepOpDefsMap() const final { return &dep_outputs; }
};

template <>
struct OpSelector<OpType::kSQDiffSum> {
  using type = AggSqDiffSumOp;
};

/**************** VARIANCE/VARIANCEP operator *****************/
class AggVarianceOp : public AggDepOp {
 public:
  AggVarianceOp(const XformShPtr& parent_xform,
                const LayoutAttrInfo& input_info,
                const VisitedInputsSetShPtr& visited_inputs,
                const bool is_pop)
      : AggDepOp(parent_xform, input_info, visited_inputs, false)
      , dep_outputs{buildDependencyOutputs(input_info)}
      , is_pop_{is_pop} {
    validateInputs();
    validateInputBuffers();
  }
  ~AggVarianceOp() override = default;
  static OpType operatorType(const bool is_pop) {
    return (is_pop ? OpType::kVarianceP : OpType::kVariance);
  }
  OpType getOpType() const override { return operatorType(is_pop_); }
  SQLTypeInfo getOutputType() const final;
  gfx::BufferAttrType getOutputBufferAttrType() const final {
    return gfx::getFloatEquivalentType(AggOp::getOutputBufferAttrType());
  }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;
  bool isPopulation() const { return is_pop_; }

  class Evaluator : public OpEvaluator {
   public:
    explicit Evaluator(const AggVarianceOp* parent_xform_op)
        : OpEvaluator(parent_xform_op), is_pop_{false} {}
    explicit Evaluator(const AggVarianceOp* parent_xform_op, const bool is_pop)
        : OpEvaluator(parent_xform_op), is_pop_{is_pop} {}
    OpType getOpType() const final { return operatorType(is_pop_); }
    static OpEvaluatorShPtr create(
        const AggVarianceOp* parent_xform_op,
        const XformOp::EvaluatedDepOpMap& dependency_results,
        const std::string& count_attr,
        const std::string& sqdiff_sum_attr,
        // if true, calculate population variance, otherwise sample variance
        const bool is_pop);

   private:
    const bool is_pop_;
  };

 protected:
  static DepOpDefsMap buildDependencyOutputs(const LayoutAttrInfo& input_info);
  const DepOpDefsMap dep_outputs;

 private:
  const XformOp::EvalResult evaluateOp(
      const std::string& evaluator_name,
      InteropBufferMgr* mapped_buffers,
      const EvaluatedDepOpMap& dependency_results) override;

  const DepOpMap* getDependencyOps(const std::string* op_type = nullptr) const final;
  const DepOpDefsMap* getDepOpDefsMap() const final { return &dep_outputs; }

  const bool is_pop_;
};

template <>
struct OpSelector<OpType::kVariance> {
  using type = AggVarianceOp;
};

template <>
struct OpSelector<OpType::kVarianceP> {
  using type = AggVarianceOp;
};

/****************** STDDEV/STDDEVP operator *******************/
class AggStdDevOp : public AggDepOp {
 public:
  AggStdDevOp(const XformShPtr& parent_xform,
              const LayoutAttrInfo& input_info,
              const VisitedInputsSetShPtr& visited_inputs,
              const bool is_pop)
      : AggDepOp(parent_xform, input_info, visited_inputs, false), is_pop_{is_pop} {
    validateInputs();
    validateInputBuffers();
  }
  ~AggStdDevOp() override = default;
  static OpType operatorType(const bool is_pop) {
    return (is_pop ? OpType::kStdDevP : OpType::kStdDev);
  }
  OpType getOpType() const override { return operatorType(is_pop_); }
  SQLTypeInfo getOutputType() const final;
  gfx::BufferAttrType getOutputBufferAttrType() const final {
    return gfx::getFloatEquivalentType(AggOp::getOutputBufferAttrType());
  }
  DepOpInfoMap getRequiredDependencyInfo() const override;
  void setDependency(const XformOpShPtr& op) override;

  class Evaluator : public OpEvaluator {
   public:
    explicit Evaluator(const AggStdDevOp* parent_xform_op)
        : OpEvaluator(parent_xform_op), is_pop_{false} {}
    explicit Evaluator(const AggStdDevOp* parent_xform_op, const bool is_pop)
        : OpEvaluator(parent_xform_op), is_pop_{is_pop} {}
    OpType getOpType() const final { return operatorType(is_pop_); }
    static OpEvaluatorShPtr create(const AggStdDevOp* op,
                                   const XformOp::EvaluatedDepOpMap& dependency_results,
                                   const std::string& variance_attr,
                                   const bool is_pop);

   private:
    const bool is_pop_;
  };

 private:
  static const DepOpDefsMap dep_outputs;

  const XformOp::EvalResult evaluateOp(
      const std::string& evaluator_name,
      InteropBufferMgr* mapped_buffers,
      const EvaluatedDepOpMap& dependency_results) override;

  const DepOpMap* getDependencyOps(const std::string* op_type = nullptr) const override;
  const DepOpDefsMap* getDepOpDefsMap() const override { return &dep_outputs; }

  const bool is_pop_;
};

template <>
struct OpSelector<OpType::kStdDev> {
  using type = AggStdDevOp;
};

template <>
struct OpSelector<OpType::kStdDevP> {
  using type = AggStdDevOp;
};

/********************* DISTINCT operator **********************/
class AggDistinctOp : public AggOp {
 public:
  using Evaluator = AggDistinctEvaluator;
  AggDistinctOp(const XformShPtr& parent_xform,
                const LayoutAttrInfo& input_info,
                const VisitedInputsSetShPtr& visited_inputs)
      : AggOp(parent_xform, input_info, visited_inputs, true) {
    validateInputs();
    validateInputBuffers();
  }
  ~AggDistinctOp() override = default;
  static OpType operatorType() { return OpType::kDistinct; }
  OpType getOpType() const final { return operatorType(); }

 private:
  void validateInputs() const final;
  const XformOp::EvalResult evaluateOp(const std::string& evaluator_name,
                                       InteropBufferMgr* mapped_buffers,
                                       const EvaluatedDepOpMap& dependency_results) final;
};

template <>
struct OpSelector<OpType::kDistinct> {
  using type = AggDistinctOp;
};

/******************* COUNTDISTINCT operator *******************/
class AggCountDistinctOp : public AggDepOp {
 public:
  AggCountDistinctOp(const XformShPtr& parent_xform,
                     const LayoutAttrInfo& input_info,
                     const VisitedInputsSetShPtr& visited_inputs)
      : AggDepOp(parent_xform, input_info, visited_inputs, false) {
    validateInputs();
    validateInputBuffers();
  }
  ~AggCountDistinctOp() override = default;
  static OpType operatorType() { return OpType::kCountDistinct; }

  OpType getOpType() const final { return operatorType(); }
  SQLTypeInfo getOutputType() const final { return SQLTypeInfo(kINT, true); }
  gfx::BufferAttrType getOutputBufferAttrType() const final {
    return gfx::BufferAttrType::kUint;
  }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

  class Evaluator : public OpEvaluator {
   public:
    explicit Evaluator(const AggCountDistinctOp* parent_xform_op)
        : OpEvaluator(parent_xform_op) {}
    OpType getOpType() const final { return operatorType(); }
    static OpEvaluatorShPtr create(const AggCountDistinctOp* parent_xform_op,
                                   const XformOp::EvaluatedDepOpMap& dependency_results,
                                   const std::string& distinct_attr);
  };

 private:
  static const DepOpDefsMap dep_outputs;

  void validateInputs() const final;
  const XformOp::EvalResult evaluateOp(const std::string& evaluator_name,
                                       InteropBufferMgr* mapped_buffers,
                                       const EvaluatedDepOpMap& dependency_results) final;

  const DepOpMap* getDependencyOps(const std::string* op_type = nullptr) const final;
  const DepOpDefsMap* getDepOpDefsMap() const final { return &dep_outputs; }
};

template <>
struct OpSelector<OpType::kCountDistinct> {
  using type = AggCountDistinctOp;
};

/***************** DISTINCT_HISTOGRAM operator ****************/
class AggDistinctHistogramOp : public AggOp {
 public:
  using Props = AggDistinctHistogramProps;
  using Evaluator = AggDistinctHistogramEvaluator;

  AggDistinctHistogramOp(const XformShPtr& parent_xform,
                         const LayoutAttrInfo& input_info,
                         const VisitedInputsSetShPtr& visited_inputs,
                         const bool approximate = Props::defaultApproximate(),
                         const size_t num_bins = Props::defaultNumBins())
      : AggOp(parent_xform, input_info, visited_inputs, true)
      , props_{approximate, num_bins} {
    validateInputs();
    validateInputBuffers();
  }
  ~AggDistinctHistogramOp() override = default;
  static OpType operatorType() { return OpType::kDistinctHistogram; }
  OpType getOpType() const final { return operatorType(); }

  static void serializeFromProps(std::stringstream& ss, const Props& props) {
    ss << serializeOpType(operatorType());
    props.serialize(ss);
  }

 private:
  void validateInputs() const final;
  const XformOp::EvalResult evaluateOp(const std::string& evaluator_name,
                                       InteropBufferMgr* mapped_buffers,
                                       const EvaluatedDepOpMap& dependency_results) final;

  void serializeProps(std::stringstream& ss) const final { props_.serialize(ss); }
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
struct OpSelector<OpType::kDistinctHistogram> {
  using type = AggDistinctHistogramOp;
};

/******************* MEDIAN/QUANTILE operator *****************/
class AggQuantileOp : public AggDepOp {
 public:
  using Props = AggQuantileProps;
  using Evaluator = AggQuantileEvaluator;

  AggQuantileOp(
      const XformShPtr& parent_xform,
      const LayoutAttrInfo& input_info,
      const VisitedInputsSetShPtr& visited_inputs,
      const uint16_t num_quantiles,
      const bool include_extrema = Props::defaultIncludeExtrema(),
      const bool approximate = AggDistinctHistogramOp::Props::defaultApproximate(),
      const size_t num_bins = AggDistinctHistogramOp::Props::defaultNumBins());

  AggQuantileOp(
      const XformShPtr& parent_xform,
      const LayoutAttrInfo& input_info,
      const VisitedInputsSetShPtr& visited_inputs,
      const bool approximate = AggDistinctHistogramOp::Props::defaultApproximate(),
      const size_t num_bins = AggDistinctHistogramOp::Props::defaultNumBins());

  AggQuantileOp(const XformShPtr& parent_xform,
                const LayoutAttrInfo& input_info,
                const VisitedInputsSetShPtr& visited_inputs,
                const JSONLocation& json_loc);

  ~AggQuantileOp() override = default;

  static OpType operatorType(const bool is_median) {
    return (is_median ? OpType::kMedian : OpType::kQuantile);
  }
  OpType getOpType() const final { return operatorType(is_median_); }

  // NOTE: quantile is a floating-pt value to properly handle the case
  // where the quantile lands in-between two values.
  SQLTypeInfo getOutputType() const final;
  gfx::BufferAttrType getOutputBufferAttrType() const final {
    return gfx::getFloatEquivalentType(AggOp::getOutputBufferAttrType());
  }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

  const Props& getProps() const { return props_; }

 private:
  const XformOp::EvalResult evaluateOp(const std::string& evaluator_name,
                                       InteropBufferMgr* mapped_buffers,
                                       const EvaluatedDepOpMap& dependency_results) final;

  const DepOpMap* getDependencyOps(const std::string* op_type = nullptr) const final;
  const DepOpDefsMap* getDepOpDefsMap() const final { return &dep_outputs_; }

  void serializeProps(std::stringstream& ss) const final { props_.serialize(ss); }
  static std::vector<AnyDataType> deserializeProps(std::istringstream& ss) {
    return Props::deserialize(ss);
  }
  static void serializePropsFromJSONObj(std::stringstream& ss,
                                        const JSONLocation& json_loc);

  const bool is_median_;
  const Props props_;
  DepOpDefsMap dep_outputs_;

  friend XformOp;  // friending XformOp to expose the
                   // deserializeProps/serializePropsFromJSONObj static functions
};

template <>
struct OpSelector<OpType::kMedian> {
  using type = AggQuantileOp;
};

template <>
struct OpSelector<OpType::kQuantile> {
  using type = AggQuantileOp;
};

/******************** TOPK/BOTTOMK operator *******************/
class AggTopBottomKOp : public AggDepOp {
 public:
  using Evaluator = AggTopBottomKEvaluator;
  AggTopBottomKOp(const bool ascending,
                  const uint16_t k,
                  const XformShPtr& parent_xform,
                  const LayoutAttrInfo& input_info,
                  const VisitedInputsSetShPtr& visited_inputs)
      : AggDepOp(parent_xform, input_info, visited_inputs, true), asc_{ascending}, k_{k} {
    validateInputs();
    validateInputBuffers();
  }
  ~AggTopBottomKOp() override = default;

  static OpType operatorType(const bool asc) {
    return (asc ? OpType::kBottomK : OpType::kTopK);
  }
  OpType getOpType() const final { return operatorType(asc_); }

  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

 private:
  static const DepOpDefsMap dep_outputs;
  const bool asc_;
  const uint16_t k_;

  void validateInputs() const final;
  const XformOp::EvalResult evaluateOp(const std::string& evaluator_name,
                                       InteropBufferMgr* mapped_buffers,
                                       const EvaluatedDepOpMap& dependency_results) final;

  const DepOpMap* getDependencyOps(const std::string* op_type = nullptr) const final;
  const DepOpDefsMap* getDepOpDefsMap() const final { return &dep_outputs; }
};

template <>
struct OpSelector<OpType::kTopK> {
  using type = AggTopBottomKOp;
};

template <>
struct OpSelector<OpType::kBottomK> {
  using type = AggTopBottomKOp;
};

}  // namespace QueryRenderer
