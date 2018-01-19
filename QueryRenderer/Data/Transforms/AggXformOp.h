#ifndef QUERYRENDERER_AGGXFORMOP_H_
#define QUERYRENDERER_AGGXFORMOP_H_

#include "XformOp.h"

namespace QueryRenderer {

class AggOp : public XformOp {
 public:
  virtual ~AggOp() {}

  virtual SQLTypeInfo getOutputType() const;
  virtual ::Rendering::GL::Resources::GLBufferAttrType getOutputGLType() const;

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
                                      const EvaluatedDepOpMap& dependencyResults) final;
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
  ~AggStdDevOp() {}
  OpType getOpType() const final { return OpType::STDDEV; }
  SQLTypeInfo getOutputType() const final;
  ::Rendering::GL::Resources::GLBufferAttrType getOutputGLType() const final {
    return ::Rendering::GL::Resources::getFltEquivType(AggOp::getOutputGLType());
  }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

 private:
  static const DepOpDefsMap depoutputs;

  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;

  const DepOpMap* _getDependencyOps(const OpType* opType = nullptr) const final;
  const DepOpDefsMap* _getDepOpDefsMap() const final { return &depoutputs; }
};

class AggStdDevPOp : public AggDepOp {
 public:
  AggStdDevPOp(const XformShPtr& prntXform,
               const std::string& inputAttrName,
               const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
               std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggDepOp(prntXform, inputAttrName, dataLayout, visitedInputs, false) {
    _validateInputs();
    _validateInputBuffers();
  }
  ~AggStdDevPOp() {}
  OpType getOpType() const final { return OpType::STDDEVP; }
  SQLTypeInfo getOutputType() const final;
  ::Rendering::GL::Resources::GLBufferAttrType getOutputGLType() const final {
    return ::Rendering::GL::Resources::getFltEquivType(AggOp::getOutputGLType());
  }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

 private:
  static const DepOpDefsMap depoutputs;

  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;

  const DepOpMap* _getDependencyOps(const OpType* opType = nullptr) const final;
  const DepOpDefsMap* _getDepOpDefsMap() const final { return &depoutputs; }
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

 private:
  static const DepOpDefsMap depoutputs;

  void _validateInputs() const final;
  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;

  const DepOpMap* _getDependencyOps(const OpType* opType = nullptr) const final;
  const DepOpDefsMap* _getDepOpDefsMap() const final { return &depoutputs; }
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_AGGXFORMOP_H_
