#ifndef QUERYRENDERER_AGGXFORMOP_H_
#define QUERYRENDERER_AGGXFORMOP_H_

#include "XformOp.h"
#include "thrust/QueryDataThrustAggregator.h"

namespace QueryRenderer {

class AggOp : public XformOp {
 public:
  virtual ~AggOp() {}

  virtual SQLTypeInfo getOutputType() const;
  virtual ::Rendering::GL::Resources::GLBufferAttrType getOutputGLType() const;

  // extracts the input attr name for aggregator ops.
  // The should all only have 1 input.
  // Primarily used as an accessor for
  struct AggInputNameExtractor {
    using result_type = std::string;

    result_type operator()(const XformOpShPtr& xformop) {
      CHECK(xformop);
      const auto& inputs = xformop->getInputs();
      CHECK_EQ(inputs.size(), 1);
      return inputs.begin()->attrName;
    }
  };

  std::string getInputAttrName() const {
    CHECK_EQ(_inputs.size(), 1);
    return _inputs.begin()->attrName;
  }

  const ::Rendering::GL::Resources::GLBufferLayoutShPtr getInputAttrLayout() const {
    CHECK_EQ(_inputs.size(), 1);
    return _inputs.begin()->dataLayout;
  }

 protected:
  AggOp(const XformShPtr& prntXform,
        const std::string& inputAttrName,
        const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
        std::shared_ptr<std::unordered_set<std::string>>& visitedInputs,
        const bool isVectorOp)
      : XformOp(prntXform, inputAttrName, dataLayout, isVectorOp), _visitedInputs(visitedInputs) {}

  void _validateInputBuffers();

  mutable std::shared_ptr<std::unordered_set<std::string>> _visitedInputs;
};

class AggDepOp : public AggOp {
 public:
  virtual ~AggDepOp() {}
  bool isDependentOp() const final { return true; }

 protected:
  AggDepOp(const XformShPtr& prntXform,
           const std::string& inputAttrName,
           const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
           std::shared_ptr<std::unordered_set<std::string>>& visitedInputs,
           const bool isVectorOp)
      : AggOp(prntXform, inputAttrName, dataLayout, visitedInputs, isVectorOp) {}

  mutable DepOpMap _dependentOps;
};

class AggCountOp : public AggOp {
 public:
  AggCountOp(const XformShPtr& prntXform,
             const std::string& inputAttrName,
             const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
             std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputAttrName, dataLayout, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }

  ~AggCountOp() {}
  OpType getOpType() const final { return OpType::COUNT; }
  SQLTypeInfo getOutputType() const final { return SQLTypeInfo(kINT, true); }
  ::Rendering::GL::Resources::GLBufferAttrType getOutputGLType() const final {
    return ::Rendering::GL::Resources::GLBufferAttrType::UINT;
  }

  class Evaluator : public thrust::ThrustSumOpEvaluator {
   private:
    Evaluator() : ThrustSumOpEvaluator(0) {}
    Evaluator(const int64_t invalid_key) : ThrustSumOpEvaluator(invalid_key) {}

    void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
               const size_t numbytes,
               const std::string& columnName,
               const QueryDataType columnDataType,
               const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
               const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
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

class AggValidOp : public AggOp {
 public:
  AggValidOp(const XformShPtr& prntXform,
             const std::string& inputAttrName,
             const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
             std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputAttrName, dataLayout, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggValidOp() {}
  OpType getOpType() const final { return OpType::COUNT_VALID; }
  SQLTypeInfo getOutputType() const final { return SQLTypeInfo(kINT, true); }
  ::Rendering::GL::Resources::GLBufferAttrType getOutputGLType() const final {
    return ::Rendering::GL::Resources::GLBufferAttrType::UINT;
  }

  class Evaluator : public thrust::ThrustSumOpEvaluator {
   private:
    Evaluator() : ThrustSumOpEvaluator(0) {}
    Evaluator(const int64_t invalid_key) : ThrustSumOpEvaluator(invalid_key) {}

    void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
               const size_t numbytes,
               const std::string& columnName,
               const QueryDataType columnDataType,
               const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
               const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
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

class AggMissingOp : public AggOp {
 public:
  AggMissingOp(const XformShPtr& prntXform,
               const std::string& inputAttrName,
               const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
               std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputAttrName, dataLayout, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggMissingOp() {}
  OpType getOpType() const final { return OpType::COUNT_MISSING; }
  SQLTypeInfo getOutputType() const final { return SQLTypeInfo(kINT, true); }
  ::Rendering::GL::Resources::GLBufferAttrType getOutputGLType() const final {
    return ::Rendering::GL::Resources::GLBufferAttrType::UINT;
  }

  class Evaluator : public thrust::ThrustSumOpEvaluator {
   private:
    Evaluator() : ThrustSumOpEvaluator(0) {}
    Evaluator(const int64_t invalid_key) : ThrustSumOpEvaluator(invalid_key) {}

    void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
               const size_t numbytes,
               const std::string& columnName,
               const QueryDataType columnDataType,
               const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
               const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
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

class AggMinOp : public AggOp {
 public:
  AggMinOp(const XformShPtr& prntXform,
           const std::string& inputAttrName,
           const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
           std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputAttrName, dataLayout, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggMinOp() {}
  OpType getOpType() const final { return OpType::MIN; }

  class Evaluator : public thrust::ThrustOpEvaluator {
   public:
    void merge(const OpEvaluator& op) override final;

   private:
    Evaluator() : ThrustOpEvaluator(0) {}
    Evaluator(const int64_t invalid_key) : ThrustOpEvaluator(invalid_key) {}

    void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
               const size_t numbytes,
               const std::string& columnName,
               const QueryDataType columnDataType,
               const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
               const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
               const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) final;

    static void validateData(const AggDataList& data);

    void initWithEmptyData() final;

    friend class OpEvaluator;
    friend class ThrustOpEvaluator;
  };

 private:
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;
};

class AggMaxOp : public AggOp {
 public:
  AggMaxOp(const XformShPtr& prntXform,
           const std::string& inputAttrName,
           const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
           std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputAttrName, dataLayout, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggMaxOp() {}
  OpType getOpType() const final { return OpType::MAX; }

  class Evaluator : public thrust::ThrustOpEvaluator {
   public:
    void merge(const OpEvaluator& op) override final;

   private:
    Evaluator() : ThrustOpEvaluator(0) {}
    Evaluator(const int64_t invalid_key) : ThrustOpEvaluator(invalid_key) {}

    void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
               const size_t numbytes,
               const std::string& columnName,
               const QueryDataType columnDataType,
               const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
               const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
               const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) final;

    static void validateData(const AggDataList& data);

    void initWithEmptyData() final;

    friend class OpEvaluator;
    friend class ThrustOpEvaluator;
  };

 private:
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;
};

class AggSumOp : public AggOp {
 public:
  AggSumOp(const XformShPtr& prntXform,
           const std::string& inputAttrName,
           const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
           std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputAttrName, dataLayout, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggSumOp() {}
  OpType getOpType() const final { return OpType::SUM; }

  class Evaluator : public thrust::ThrustSumOpEvaluator {
   private:
    Evaluator() : ThrustSumOpEvaluator(0) {}
    Evaluator(const int64_t invalid_key) : ThrustSumOpEvaluator(invalid_key) {}

    void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
               const size_t numbytes,
               const std::string& columnName,
               const QueryDataType columnDataType,
               const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
               const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
               const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) final;

    friend class OpEvaluator;
    friend class ThrustOpEvaluator;
  };

 private:
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;
};

class AggAvgOp : public AggDepOp {
 public:
  AggAvgOp(const XformShPtr& prntXform,
           const std::string& inputAttrName,
           const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
           std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggDepOp(prntXform, inputAttrName, dataLayout, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggAvgOp() {}
  OpType getOpType() const final { return OpType::AVG; }
  SQLTypeInfo getOutputType() const final;
  ::Rendering::GL::Resources::GLBufferAttrType getOutputGLType() const final {
    return ::Rendering::GL::Resources::getFltEquivType(AggOp::getOutputGLType());
  }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

  class Evaluator : public OpEvaluator {
   public:
    static OpEvaluatorShPtr create(const XformOp::EvaluatedDepOpMap& dependencyResults,
                                   const std::string& countattr,
                                   const std::string& sumattr);

   protected:
    Evaluator() : OpEvaluator() {}
  };

 private:
  static const DepOpDefsMap depoutputs;

  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;

  const DepOpMap* _getDependencyOps(const OpType* opType = nullptr) const final;
  const DepOpDefsMap* _getDepOpDefsMap() const final { return &depoutputs; }
};

class AggSqDiffSumOp : public AggDepOp {
 public:
  AggSqDiffSumOp(const XformShPtr& prntXform,
                 const std::string& inputAttrName,
                 const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                 std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggDepOp(prntXform, inputAttrName, dataLayout, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggSqDiffSumOp() {}
  OpType getOpType() const final { return OpType::SQDIFFSUM; }
  SQLTypeInfo getOutputType() const final;
  ::Rendering::GL::Resources::GLBufferAttrType getOutputGLType() const final {
    return ::Rendering::GL::Resources::getFltEquivType(AggOp::getOutputGLType());
  }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

  class Evaluator : public thrust::ThrustSumOpEvaluator {
   private:
    Evaluator() : ThrustSumOpEvaluator(0) {}
    Evaluator(const int64_t invalid_key) : ThrustSumOpEvaluator(invalid_key) {}
    Evaluator(const int64_t invalid_key, const OpEvaluatorShPtr& avgOp);

    void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
               const size_t numbytes,
               const std::string& columnName,
               const QueryDataType columnDataType,
               const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
               const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
               const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) final;

    std::shared_ptr<AnyDataType> avg_result_;

    friend class OpEvaluator;
    friend class ThrustOpEvaluator;
  };

 private:
  static const DepOpDefsMap depoutputs;

  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;
  const DepOpMap* _getDependencyOps(const OpType* opType = nullptr) const final;
  const DepOpDefsMap* _getDepOpDefsMap() const final { return &depoutputs; }
};

class AggVarianceOp : public AggDepOp {
 public:
  AggVarianceOp(const XformShPtr& prntXform,
                const std::string& inputAttrName,
                const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggDepOp(prntXform, inputAttrName, dataLayout, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  virtual ~AggVarianceOp() {}
  virtual OpType getOpType() const { return OpType::VARIANCE; }
  SQLTypeInfo getOutputType() const final;
  ::Rendering::GL::Resources::GLBufferAttrType getOutputGLType() const final {
    return ::Rendering::GL::Resources::getFltEquivType(AggOp::getOutputGLType());
  }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

  class Evaluator : public OpEvaluator {
   public:
    static OpEvaluatorShPtr create(
        const XformOp::EvaluatedDepOpMap& dependencyResults,
        const std::string& countattr,
        const std::string& sqdiffsumattr,
        const bool is_pop);  // if true, calculate population variance, otherwise sample variance

   protected:
    Evaluator() : OpEvaluator() {}
  };

 protected:
  static const DepOpDefsMap depoutputs;

 private:
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults);

  const DepOpMap* _getDependencyOps(const OpType* opType = nullptr) const final;
  const DepOpDefsMap* _getDepOpDefsMap() const final { return &depoutputs; }
};

class AggVariancePOp : public AggVarianceOp {
 public:
  AggVariancePOp(const XformShPtr& prntXform,
                 const std::string& inputAttrName,
                 const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                 std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggVarianceOp(prntXform, inputAttrName, dataLayout, visitedInputs) {}
  ~AggVariancePOp() {}
  OpType getOpType() const final { return OpType::VARIANCEP; }

 private:
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) override final;
};

class AggStdDevOp : public AggDepOp {
 public:
  AggStdDevOp(const XformShPtr& prntXform,
              const std::string& inputAttrName,
              const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
              std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggDepOp(prntXform, inputAttrName, dataLayout, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  virtual ~AggStdDevOp() {}
  OpType getOpType() const override { return OpType::STDDEV; }
  SQLTypeInfo getOutputType() const final;
  ::Rendering::GL::Resources::GLBufferAttrType getOutputGLType() const final {
    return ::Rendering::GL::Resources::getFltEquivType(AggOp::getOutputGLType());
  }
  DepOpInfoMap getRequiredDependencyInfo() const override;
  void setDependency(const XformOpShPtr& op) override;

  class Evaluator : public OpEvaluator {
   public:
    static OpEvaluatorShPtr create(const XformOp* op,
                                   const XformOp::EvaluatedDepOpMap& dependencyResults,
                                   const std::string& varianceattr);

   protected:
    Evaluator() : OpEvaluator() {}
  };

 private:
  static const DepOpDefsMap depoutputs;

  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) override;

  const DepOpMap* _getDependencyOps(const OpType* opType = nullptr) const override;
  const DepOpDefsMap* _getDepOpDefsMap() const override { return &depoutputs; }
};

class AggStdDevPOp : public AggStdDevOp {
 public:
  AggStdDevPOp(const XformShPtr& prntXform,
               const std::string& inputAttrName,
               const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
               std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggStdDevOp(prntXform, inputAttrName, dataLayout, visitedInputs) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggStdDevPOp() {}
  OpType getOpType() const final { return OpType::STDDEVP; }
  DepOpInfoMap getRequiredDependencyInfo() const override final;
  void setDependency(const XformOpShPtr& op) override final;

 private:
  static const DepOpDefsMap depoutputs;

  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) override final;

  const DepOpMap* _getDependencyOps(const OpType* opType = nullptr) const override final;
  const DepOpDefsMap* _getDepOpDefsMap() const override final { return &depoutputs; }
};

class AggDistinctOp : public AggOp {
 public:
  AggDistinctOp(const XformShPtr& prntXform,
                const std::string& inputAttrName,
                const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputAttrName, dataLayout, visitedInputs, true) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggDistinctOp() {}
  OpType getOpType() const final { return OpType::DISTINCT; }

  class Evaluator : public thrust::ThrustOpEvaluator {
   public:
    static OpEvaluatorShPtr mergeEvaluators(std::vector<OpEvaluatorShPtr>& evaluator_data);

   private:
    Evaluator() : ThrustOpEvaluator(0) {}
    Evaluator(const int64_t invalid_key) : ThrustOpEvaluator(invalid_key) {}

    void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
               const size_t numbytes,
               const std::string& columnName,
               const QueryDataType columnDataType,
               const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
               const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
               const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) final;

    static void validateData(const AggDataList& data);
    void initWithEmptyData() final;

    friend class OpEvaluator;
    friend class ThrustOpEvaluator;
  };

 private:
  void _validateInputs() const final;
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;
};

class AggCountDistinctOp : public AggDepOp {
 public:
  AggCountDistinctOp(const XformShPtr& prntXform,
                     const std::string& inputAttrName,
                     const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                     std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggDepOp(prntXform, inputAttrName, dataLayout, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggCountDistinctOp() {}
  OpType getOpType() const final { return OpType::COUNTDISTINCT; }
  SQLTypeInfo getOutputType() const final { return SQLTypeInfo(kINT, true); }
  ::Rendering::GL::Resources::GLBufferAttrType getOutputGLType() const final {
    return ::Rendering::GL::Resources::GLBufferAttrType::UINT;
  }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

  class Evaluator : public OpEvaluator {
   public:
    static OpEvaluatorShPtr create(const XformOp::EvaluatedDepOpMap& dependencyResults,
                                   const std::string& distinctattr);

   protected:
    Evaluator() : OpEvaluator() {}
  };

 private:
  static const DepOpDefsMap depoutputs;

  void _validateInputs() const final;
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;

  const DepOpMap* _getDependencyOps(const OpType* opType = nullptr) const final;
  const DepOpDefsMap* _getDepOpDefsMap() const final { return &depoutputs; }
};

class AggDistinctHistogramOp : public AggOp {
 public:
  AggDistinctHistogramOp(const XformShPtr& prntXform,
                         const std::string& inputAttrName,
                         const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                         std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputAttrName, dataLayout, visitedInputs, true) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggDistinctHistogramOp() {}
  OpType getOpType() const final { return OpType::DISTINCT_HISTOGRAM; }

  class Evaluator : public thrust::ThrustOpEvaluator {
   public:
    static OpEvaluatorShPtr mergeEvaluators(std::vector<OpEvaluatorShPtr>& evaluator_data);

   private:
    Evaluator() : ThrustOpEvaluator(0) {}
    Evaluator(const int64_t invalid_key) : ThrustOpEvaluator(invalid_key) {}

    void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
               const size_t numbytes,
               const std::string& columnName,
               const QueryDataType columnDataType,
               const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
               const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
               const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) final;

    static void validateData(const AggDataList& data);
    void initWithEmptyData() final;

    friend class OpEvaluator;
    friend class ThrustOpEvaluator;
  };

 private:
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;
};

class AggMedianOp : public AggDepOp {
 public:
  AggMedianOp(const XformShPtr& prntXform,
              const std::string& inputAttrName,
              const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
              std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggDepOp(prntXform, inputAttrName, dataLayout, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggMedianOp() {}

  OpType getOpType() const final { return OpType::MEDIAN; }

  // NOTE: median is a floating-pt value to properly handle the case
  // where there is an even number of values to compute the median
  SQLTypeInfo getOutputType() const final;
  ::Rendering::GL::Resources::GLBufferAttrType getOutputGLType() const final {
    return ::Rendering::GL::Resources::getFltEquivType(AggOp::getOutputGLType());
  }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

  class Evaluator : public OpEvaluator {
   public:
    static OpEvaluatorShPtr create(const XformOp::EvaluatedDepOpMap& dependencyResults,
                                   const std::string& distincthistogramattr);

   protected:
    Evaluator() : OpEvaluator() {}
  };

 private:
  static const DepOpDefsMap depoutputs;
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;

  const DepOpMap* _getDependencyOps(const OpType* opType = nullptr) const final;
  const DepOpDefsMap* _getDepOpDefsMap() const final { return &depoutputs; }
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_AGGXFORMOP_H_
