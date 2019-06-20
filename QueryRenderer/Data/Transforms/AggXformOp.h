#ifndef QUERYRENDERER_AGGXFORMOP_H_
#define QUERYRENDERER_AGGXFORMOP_H_

#include "XformOp.h"
#include "thrust/QueryDataThrustAggregator.h"

namespace QueryRenderer {

class AggOp : public XformOp {
 public:
  ~AggOp() override {}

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
      return inputs.begin()->attrName;
    }
  };

  CudaMappedBuffers::InputInfo getInputInfo() const {
    CHECK_EQ(_inputs.size(), 1u);
    return *(_inputs.begin());
  }

  std::string getInputAttrName() const {
    CHECK_EQ(_inputs.size(), 1u);
    return _inputs.begin()->attrName;
  }

 protected:
  AggOp(const XformShPtr& prntXform,
        const CudaMappedBuffers::InputInfo& inputInfo,
        std::shared_ptr<std::unordered_set<std::string>>& visitedInputs,
        const bool isVectorOp)
      : XformOp(prntXform, inputInfo, isVectorOp), _visitedInputs(visitedInputs) {}

  void _validateInputBuffers();

  mutable std::shared_ptr<std::unordered_set<std::string>> _visitedInputs;
};

class AggDepOp : public AggOp {
 public:
  ~AggDepOp() override {}
  bool isDependentOp() const final { return true; }

 protected:
  AggDepOp(const XformShPtr& prntXform,
           const CudaMappedBuffers::InputInfo& inputInfo,
           std::shared_ptr<std::unordered_set<std::string>>& visitedInputs,
           const bool isVectorOp)
      : AggOp(prntXform, inputInfo, visitedInputs, isVectorOp) {}

  mutable DepOpMap _dependentOps;
};

/*********************** COUNT operator ***********************/
class AggCountOp : public AggOp {
 public:
  AggCountOp(const XformShPtr& prntXform,
             const CudaMappedBuffers::InputInfo& inputInfo,
             std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputInfo, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }

  ~AggCountOp() override {}

  static OpType operatorType() { return OpType::COUNT; }
  OpType getOpType() const final { return operatorType(); }
  SQLTypeInfo getOutputType() const final { return SQLTypeInfo(kINT, true); }
  ::GfxDriver::BufferAttrType getOutputBufferAttrType() const final {
    return ::GfxDriver::BufferAttrType::kUint;
  }

  class Evaluator : public thrust::ThrustCountOpEvaluator {
   public:
    OpType getOpType() const final { return operatorType(); }

   private:
    Evaluator(const AggCountOp* prnt_xform_op)
        : ThrustCountOpEvaluator(prnt_xform_op, 0) {}
    Evaluator(const AggCountOp* prnt_xform_op, const int64_t invalid_key)
        : ThrustCountOpEvaluator(prnt_xform_op, invalid_key) {}

    void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
               const size_t numbytes,
               const CudaMappedBuffers::InputInfo& inputinfo,
               const QueryDataType columnDataType,
               const ::GfxDriver::GL::GLLayoutManagerBuffer* buf,
               const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) final;

    friend class OpEvaluator;
    friend class ThrustOpEvaluator;
  };

 private:
  void _validateInputs() const final;
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;
};

template <>
struct OpSelector<OpType::COUNT> {
  using type = AggCountOp;
};

/*********************** VALID operator ***********************/
class AggValidOp : public AggOp {
 public:
  AggValidOp(const XformShPtr& prntXform,
             const CudaMappedBuffers::InputInfo& inputInfo,
             std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputInfo, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggValidOp() override {}
  static OpType operatorType() { return OpType::COUNT_VALID; }
  OpType getOpType() const final { return operatorType(); }
  SQLTypeInfo getOutputType() const final { return SQLTypeInfo(kINT, true); }
  ::GfxDriver::BufferAttrType getOutputBufferAttrType() const final {
    return ::GfxDriver::BufferAttrType::kUint;
  }

  class Evaluator : public thrust::ThrustCountOpEvaluator {
   public:
    OpType getOpType() const final { return operatorType(); }

   private:
    Evaluator(const AggValidOp* prnt_xform_op)
        : ThrustCountOpEvaluator(prnt_xform_op, 0) {}
    Evaluator(const AggValidOp* prnt_xform_op, const int64_t invalid_key)
        : ThrustCountOpEvaluator(prnt_xform_op, invalid_key) {}

    void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
               const size_t numbytes,
               const CudaMappedBuffers::InputInfo& inputinfo,
               const QueryDataType columnDataType,
               const ::GfxDriver::GL::GLLayoutManagerBuffer* buf,
               const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) final;

    friend class OpEvaluator;
    friend class ThrustOpEvaluator;
  };

 private:
  void _validateInputs() const final;
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;
};

template <>
struct OpSelector<OpType::COUNT_VALID> {
  using type = AggValidOp;
};

/********************** MISSING operator **********************/
class AggMissingOp : public AggOp {
 public:
  AggMissingOp(const XformShPtr& prntXform,
               const CudaMappedBuffers::InputInfo& inputInfo,
               std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputInfo, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggMissingOp() override {}
  static OpType operatorType() { return OpType::COUNT_MISSING; }
  OpType getOpType() const final { return operatorType(); }
  SQLTypeInfo getOutputType() const final { return SQLTypeInfo(kINT, true); }
  ::GfxDriver::BufferAttrType getOutputBufferAttrType() const final {
    return ::GfxDriver::BufferAttrType::kUint;
  }

  class Evaluator : public thrust::ThrustCountOpEvaluator {
   public:
    OpType getOpType() const final { return operatorType(); }

   private:
    Evaluator(const AggMissingOp* prnt_xform_op)
        : ThrustCountOpEvaluator(prnt_xform_op, 0) {}
    Evaluator(const AggMissingOp* prnt_xform_op, const int64_t invalid_key)
        : ThrustCountOpEvaluator(prnt_xform_op, invalid_key) {}

    void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
               const size_t numbytes,
               const CudaMappedBuffers::InputInfo& inputinfo,
               const QueryDataType columnDataType,
               const ::GfxDriver::GL::GLLayoutManagerBuffer* buf,
               const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) final;

    friend class OpEvaluator;
    friend class ThrustOpEvaluator;
  };

 private:
  void _validateInputs() const final;
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;
};

template <>
struct OpSelector<OpType::COUNT_MISSING> {
  using type = AggMissingOp;
};

/************************ MIN operator ************************/
class AggMinOp : public AggOp {
 public:
  AggMinOp(const XformShPtr& prntXform,
           const CudaMappedBuffers::InputInfo& inputInfo,
           std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputInfo, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggMinOp() override {}
  static OpType operatorType() { return OpType::MIN; }
  OpType getOpType() const final { return operatorType(); }

  class Evaluator : public thrust::ThrustOpEvaluator {
   public:
    OpType getOpType() const final { return operatorType(); }
    void merge(const OpEvaluator& op) final;
    static void validateData(const AggDataList& data);

   private:
    Evaluator(const AggMinOp* prnt_xform_op) : ThrustOpEvaluator(prnt_xform_op, 0) {}
    Evaluator(const AggMinOp* prnt_xform_op, const int64_t invalid_key)
        : ThrustOpEvaluator(prnt_xform_op, invalid_key) {}

    void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
               const size_t numbytes,
               const CudaMappedBuffers::InputInfo& inputinfo,
               const QueryDataType columnDataType,
               const ::GfxDriver::GL::GLLayoutManagerBuffer* buf,
               const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) final;

    void initWithNullData(const QueryDataType dataType) final;
    void initWithEmptyData(const QueryDataType dataType) final;

    friend class OpEvaluator;
    friend class ThrustOpEvaluator;
  };

 private:
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;
};

template <>
struct OpSelector<OpType::MIN> {
  using type = AggMinOp;
};

/************************ MAX operator ************************/
class AggMaxOp : public AggOp {
 public:
  AggMaxOp(const XformShPtr& prntXform,
           const CudaMappedBuffers::InputInfo& inputInfo,
           std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputInfo, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggMaxOp() override {}
  static OpType operatorType() { return OpType::MAX; }
  OpType getOpType() const final { return operatorType(); }

  class Evaluator : public thrust::ThrustOpEvaluator {
   public:
    OpType getOpType() const final { return operatorType(); }
    void merge(const OpEvaluator& op) final;
    static void validateData(const AggDataList& data);

   private:
    Evaluator(const AggMaxOp* prnt_xform_op) : ThrustOpEvaluator(prnt_xform_op, 0) {}
    Evaluator(const AggMaxOp* prnt_xform_op, const int64_t invalid_key)
        : ThrustOpEvaluator(prnt_xform_op, invalid_key) {}

    void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
               const size_t numbytes,
               const CudaMappedBuffers::InputInfo& inputinfo,
               const QueryDataType columnDataType,
               const ::GfxDriver::GL::GLLayoutManagerBuffer* buf,
               const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) final;

    void initWithNullData(const QueryDataType dataType) final;
    void initWithEmptyData(const QueryDataType dataType) final;

    friend class OpEvaluator;
    friend class ThrustOpEvaluator;
  };

 private:
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;
};

template <>
struct OpSelector<OpType::MAX> {
  using type = AggMaxOp;
};

/************************ SUM operator ************************/
class AggSumOp : public AggOp {
 public:
  AggSumOp(const XformShPtr& prntXform,
           const CudaMappedBuffers::InputInfo& inputInfo,
           std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputInfo, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggSumOp() override {}
  static OpType operatorType() { return OpType::SUM; }
  OpType getOpType() const final { return operatorType(); }

  class Evaluator : public thrust::ThrustSumOpEvaluator {
   public:
    OpType getOpType() const final { return operatorType(); }

   private:
    Evaluator(const AggSumOp* prnt_xform_op) : ThrustSumOpEvaluator(prnt_xform_op, 0) {}
    Evaluator(const AggSumOp* prnt_xform_op, const int64_t invalid_key)
        : ThrustSumOpEvaluator(prnt_xform_op, invalid_key) {}

    void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
               const size_t numbytes,
               const CudaMappedBuffers::InputInfo& inputinfo,
               const QueryDataType columnDataType,
               const ::GfxDriver::GL::GLLayoutManagerBuffer* buf,
               const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) final;

    friend class OpEvaluator;
    friend class ThrustOpEvaluator;
  };

 private:
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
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
           const CudaMappedBuffers::InputInfo& inputInfo,
           std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggDepOp(prntXform, inputInfo, visitedInputs, false)
      , depoutputs(buildDependencyOutputs(inputInfo)) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggAvgOp() override {}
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
      const CudaMappedBuffers::InputInfo& inputInfo);
  const DepOpDefsMap depoutputs;

  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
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
  AggSqDiffSumOp(const XformShPtr& prntXform,
                 const CudaMappedBuffers::InputInfo& inputInfo,
                 std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggDepOp(prntXform, inputInfo, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggSqDiffSumOp() override {}
  static OpType operatorType() { return OpType::SQDIFFSUM; }
  OpType getOpType() const final { return operatorType(); }
  SQLTypeInfo getOutputType() const final;
  ::GfxDriver::BufferAttrType getOutputBufferAttrType() const final {
    return ::GfxDriver::getFltEquivType(AggOp::getOutputBufferAttrType());
  }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

  class Evaluator : public thrust::ThrustSumOpEvaluator {
   public:
    OpType getOpType() const final { return operatorType(); }

   private:
    Evaluator(const AggSqDiffSumOp* prnt_xform_op)
        : ThrustSumOpEvaluator(prnt_xform_op, 0) {}
    Evaluator(const AggSqDiffSumOp* prnt_xform_op, const int64_t invalid_key)
        : ThrustSumOpEvaluator(prnt_xform_op, invalid_key) {}
    Evaluator(const AggSqDiffSumOp* prnt_xform_op,
              const int64_t invalid_key,
              const OpEvaluatorShPtr& avgOp);

    void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
               const size_t numbytes,
               const CudaMappedBuffers::InputInfo& inputinfo,
               const QueryDataType columnDataType,
               const ::GfxDriver::GL::GLLayoutManagerBuffer* buf,
               const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) final;

    void initWithNullData(const QueryDataType dataType) final;
    void initWithEmptyData(const QueryDataType dataType) final;

    std::shared_ptr<AnyDataType> avg_result_;

    friend class OpEvaluator;
    friend class ThrustOpEvaluator;
  };

 private:
  static const DepOpDefsMap depoutputs;

  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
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
                const CudaMappedBuffers::InputInfo& inputInfo,
                std::shared_ptr<std::unordered_set<std::string>>& visitedInputs,
                const bool is_pop)
      : AggDepOp(prntXform, inputInfo, visitedInputs, false)
      , depoutputs(buildDependencyOutputs(inputInfo))
      , is_pop_(is_pop) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggVarianceOp() override {}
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
      const CudaMappedBuffers::InputInfo& inputInfo);
  const DepOpDefsMap depoutputs;

 private:
  const XformOp::EvalResult _evaluate(
      const std::string& evaluatorName,
      CudaMappedBuffers* mappedBuffers,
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
              const CudaMappedBuffers::InputInfo& inputInfo,
              std::shared_ptr<std::unordered_set<std::string>>& visitedInputs,
              const bool is_pop)
      : AggDepOp(prntXform, inputInfo, visitedInputs, false), is_pop_(is_pop) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggStdDevOp() override {}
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
      CudaMappedBuffers* mappedBuffers,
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
  AggDistinctOp(const XformShPtr& prntXform,
                const CudaMappedBuffers::InputInfo& inputInfo,
                std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputInfo, visitedInputs, true) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggDistinctOp() override {}
  static OpType operatorType() { return OpType::DISTINCT; }
  OpType getOpType() const final { return operatorType(); }

  class Evaluator : public thrust::ThrustOpEvaluator {
   public:
    OpType getOpType() const final { return operatorType(); }
    static OpEvaluatorShPtr mergeEvaluators(
        std::vector<OpEvaluatorShPtr>& evaluator_data);
    static void validateData(const AggDataList& data);

   private:
    Evaluator(const AggDistinctOp* prnt_xform_op) : ThrustOpEvaluator(prnt_xform_op, 0) {}
    Evaluator(const AggDistinctOp* prnt_xform_op, const int64_t invalid_key)
        : ThrustOpEvaluator(prnt_xform_op, invalid_key) {}

    void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
               const size_t numbytes,
               const CudaMappedBuffers::InputInfo& inputinfo,
               const QueryDataType columnDataType,
               const ::GfxDriver::GL::GLLayoutManagerBuffer* buf,
               const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) final;

    void initWithEmptyData(const QueryDataType dataType) final;

    void initWithNullData(const QueryDataType dataType) final {
      initWithEmptyData(dataType);
    }

    friend class OpEvaluator;
    friend class ThrustOpEvaluator;
  };

 private:
  void _validateInputs() const final;
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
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
                     const CudaMappedBuffers::InputInfo& inputInfo,
                     std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggDepOp(prntXform, inputInfo, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggCountDistinctOp() override {}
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
                                      CudaMappedBuffers* mappedBuffers,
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
  struct Props {
    const bool approximate;
    const size_t num_bins;

    Props(const bool in_approximate = defaultApproximate(),
          const size_t in_num_bins = defaultNumBins())
        : approximate(in_approximate), num_bins(in_num_bins) {
      _validate();
    }
    Props(const JSONLocation& json_loc)
        : Props(getApproximateFromJSONObj(json_loc), getNumBinsFromJSONObj(json_loc)) {}
    Props(const std::vector<AnyDataType>& deserializedProps);

    void serialize(std::stringstream& ss) const;
    static std::vector<AnyDataType> deserialize(std::istringstream& ss);

    static decltype(approximate) getApproximateFromJSONObj(const JSONLocation& json_loc);
    static decltype(num_bins) getNumBinsFromJSONObj(const JSONLocation& json_loc);

    static inline decltype(approximate) defaultApproximate() { return true; }
    static inline decltype(num_bins) defaultNumBins() { return 1000; }

   private:
    void _validate() {
      if (num_bins == 0 || num_bins > 10000) {
        throw std::runtime_error("num quantiles must be in the range 1-10000");
      }
    }
  };

  AggDistinctHistogramOp(const XformShPtr& prntXform,
                         const CudaMappedBuffers::InputInfo& inputInfo,
                         std::shared_ptr<std::unordered_set<std::string>>& visitedInputs,
                         const bool approximate = Props::defaultApproximate(),
                         const size_t num_bins = Props::defaultNumBins())
      : AggOp(prntXform, inputInfo, visitedInputs, true), props_(approximate, num_bins) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggDistinctHistogramOp() override {}
  static OpType operatorType() { return OpType::DISTINCT_HISTOGRAM; }
  OpType getOpType() const final { return operatorType(); }

  static void serializeFromProps(std::stringstream& ss, const Props& props) {
    ss << serializeOpType(operatorType());
    props.serialize(ss);
  }

  class Evaluator : public thrust::ThrustOpEvaluator {
   public:
    OpType getOpType() const final { return operatorType(); }
    static OpEvaluatorShPtr mergeEvaluators(
        std::vector<OpEvaluatorShPtr>& evaluator_data);
    static void validateData(const AggDataList& data);

   private:
    Evaluator(const AggDistinctHistogramOp* prnt_xform_op)
        : ThrustOpEvaluator(prnt_xform_op, 0), props_() {}
    Evaluator(const AggDistinctHistogramOp* prnt_xform_op, const int64_t invalid_key)
        : ThrustOpEvaluator(prnt_xform_op, invalid_key), props_() {}

    Evaluator(const AggDistinctHistogramOp* prnt_xform_op,
              const int64_t invalid_key,
              const Props& props)
        : ThrustOpEvaluator(prnt_xform_op, invalid_key), props_(props) {}

    Evaluator(const AggDistinctHistogramOp* prnt_xform_op,
              const std::vector<AnyDataType>& deserializedProps)
        : ThrustOpEvaluator(prnt_xform_op, 0), props_(deserializedProps) {}

    void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
               const size_t numbytes,
               const CudaMappedBuffers::InputInfo& inputinfo,
               const QueryDataType columnDataType,
               const ::GfxDriver::GL::GLLayoutManagerBuffer* buf,
               const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) final;

    void initWithEmptyData(const QueryDataType dataType) final;

    void initWithNullData(const QueryDataType dataType) final {
      initWithEmptyData(dataType);
    }

    const Props props_;

    friend class OpEvaluator;
    friend class ThrustOpEvaluator;
  };

 private:
  void _validateInputs() const final;
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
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
  struct Props : public AggDistinctHistogramOp::Props {
    uint16_t num_quantiles;
    bool include_extrema;

    Props(const uint16_t in_num_quantiles = defaultNumQuantiles(),
          const bool in_include_extrema = defaultIncludeExtrema(),
          const bool in_approximate = AggDistinctHistogramOp::Props::defaultApproximate(),
          const size_t in_num_bins = AggDistinctHistogramOp::Props::defaultNumBins())
        : AggDistinctHistogramOp::Props(in_approximate, in_num_bins)
        , num_quantiles(in_num_quantiles)
        , include_extrema(in_include_extrema) {
      _validate();
    }
    Props(const JSONLocation& json_loc)
        : AggDistinctHistogramOp::Props(json_loc)
        , num_quantiles(getNumQuantilesFromJSONObj(json_loc))
        , include_extrema(getIncludeExtremaFromJSONObj(json_loc)) {
      _validate();
    }

    void serialize(std::stringstream& ss) const;
    static std::vector<AnyDataType> deserialize(std::istringstream& ss);

    static decltype(num_quantiles) getNumQuantilesFromJSONObj(
        const JSONLocation& json_loc);
    static decltype(include_extrema) getIncludeExtremaFromJSONObj(
        const JSONLocation& json_loc);

    static inline decltype(num_quantiles) defaultNumQuantiles() { return 2; }
    static inline decltype(include_extrema) defaultIncludeExtrema() { return false; }

   private:
    void _validate() {
      if (num_quantiles == 0 || num_quantiles > 1000) {
        throw std::runtime_error("num quantiles must be in the range 1-1000");
      }
    }
  };

  AggQuantileOp(
      const XformShPtr& prntXform,
      const CudaMappedBuffers::InputInfo& inputInfo,
      std::shared_ptr<std::unordered_set<std::string>>& visitedInputs,
      const uint16_t num_quantiles,
      const bool include_extrema = Props::defaultIncludeExtrema(),
      const bool approximate = AggDistinctHistogramOp::Props::defaultApproximate(),
      const size_t num_bins = AggDistinctHistogramOp::Props::defaultNumBins());

  AggQuantileOp(
      const XformShPtr& prntXform,
      const CudaMappedBuffers::InputInfo& inputInfo,
      std::shared_ptr<std::unordered_set<std::string>>& visitedInputs,
      const bool approximate = AggDistinctHistogramOp::Props::defaultApproximate(),
      const size_t num_bins = AggDistinctHistogramOp::Props::defaultNumBins());

  AggQuantileOp(const XformShPtr& prntXform,
                const CudaMappedBuffers::InputInfo& inputInfo,
                std::shared_ptr<std::unordered_set<std::string>>& visitedInputs,
                const JSONLocation& json_loc);

  ~AggQuantileOp() override {}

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

  class Evaluator : public thrust::ThrustDepResultOpEvaluator {
   public:
    OpType getOpType() const final {
      return operatorType(props_.num_quantiles == 2 && !props_.include_extrema);
    }
    static OpEvaluatorShPtr create(const AggQuantileOp* prnt_xform_op,
                                   const XformOp::EvaluatedDepOpMap& dependencyResults,
                                   const std::string& distincthistogramattr,
                                   const Props& props);

   protected:
    Evaluator(const AggQuantileOp* prnt_xform_op)
        : ThrustDepResultOpEvaluator(prnt_xform_op), props_() {}
    Evaluator(const AggQuantileOp* prnt_xform_op, const Props& props)
        : ThrustDepResultOpEvaluator(prnt_xform_op), props_(props) {}

   private:
    const Props props_;

    void runOpFromHistogramResults(
        const std::vector<std::shared_ptr<AnyDataType>>& distinct_histogram_results);
    void initWithEmptyData(const QueryDataType dataType) final {
      // this should not be called
      CHECK(false);
    }

    void initWithNullData(const QueryDataType dataType) final {
      initWithEmptyData(dataType);
    }
  };

 private:
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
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
  AggTopBottomKOp(const bool ascending,
                  const uint16_t k,
                  const XformShPtr& prntXform,
                  const CudaMappedBuffers::InputInfo& inputInfo,
                  std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggDepOp(prntXform, inputInfo, visitedInputs, true), asc_(ascending), k_(k) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggTopBottomKOp() override {}

  static OpType operatorType(const bool asc) {
    return (asc ? OpType::BOTTOMK : OpType::TOPK);
  }
  OpType getOpType() const final { return operatorType(asc_); }

  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

  class Evaluator : public thrust::ThrustDepResultOpEvaluator {
   public:
    OpType getOpType() const final { return operatorType(asc_); }
    static OpEvaluatorShPtr mergeEvaluators(
        std::vector<OpEvaluatorShPtr>& evaluator_data);
    static void validateData(const AggDataList& data);

   private:
    Evaluator(const AggTopBottomKOp* prnt_xform_op)
        : ThrustDepResultOpEvaluator(prnt_xform_op), asc_(false), k_(0) {}
    Evaluator(const AggTopBottomKOp* prnt_xform_op,
              const bool ascending,
              const uint16_t k)
        : ThrustDepResultOpEvaluator(prnt_xform_op), asc_(ascending), k_(k) {}

    void runOpFromDepResults(const OpEvaluatorShPtr& distinct_histogram_op) final;
    void initWithEmptyData(const QueryDataType dataType) final;

    void initWithNullData(const QueryDataType dataType) final {
      initWithEmptyData(dataType);
    }

    const bool asc_;
    const uint16_t k_;

    friend class OpEvaluator;
    friend class ThrustDepResultOpEvaluator;
  };

 private:
  static const DepOpDefsMap depoutputs;
  const bool asc_;
  const uint16_t k_;

  void _validateInputs() const final;
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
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
