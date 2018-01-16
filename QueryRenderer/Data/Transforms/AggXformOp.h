#ifndef QUERYRENDERER_AGGXFORMOP_H_
#define QUERYRENDERER_AGGXFORMOP_H_

#include "XformOp.h"

namespace QueryRenderer {

class AggOp : public XformOp {
 public:
  virtual ~AggOp() {}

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
        std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : XformOp(prntXform, inputAttrName, dataLayout), _visitedInputs(visitedInputs) {
    _validateInputs();
  }

  mutable std::shared_ptr<std::unordered_set<std::string>> _visitedInputs;

 private:
  void _validateInputs();
};

class AggDepOp : public AggOp {
 public:
  virtual ~AggDepOp() {}
  bool isDependentOp() const final { return true; }

 protected:
  AggDepOp(const XformShPtr& prntXform,
           const std::string& inputAttrName,
           const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
           std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputAttrName, dataLayout, visitedInputs) {}

  mutable DepOpMap _dependentOps;
};

class AggCountOp : public AggOp {
 public:
  AggCountOp(const XformShPtr& prntXform,
             const std::string& inputAttrName,
             const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
             std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputAttrName, dataLayout, visitedInputs) {}
  ~AggCountOp() {}
  OpType getOpType() const final { return OpType::COUNT; }

 private:
  XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                CudaMappedBuffers* mappedBuffers,
                                const EvaluatedDepOpMap& dependencyResults) final;
};

class AggValidOp : public AggOp {
 public:
  AggValidOp(const XformShPtr& prntXform,
             const std::string& inputAttrName,
             const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
             std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputAttrName, dataLayout, visitedInputs) {}
  ~AggValidOp() {}
  OpType getOpType() const final { return OpType::COUNT_VALID; }

 private:
  XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                CudaMappedBuffers* mappedBuffers,
                                const EvaluatedDepOpMap& dependencyResults) final;
};

class AggMissingOp : public AggOp {
 public:
  AggMissingOp(const XformShPtr& prntXform,
               const std::string& inputAttrName,
               const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
               std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputAttrName, dataLayout, visitedInputs) {}
  ~AggMissingOp() {}
  OpType getOpType() const final { return OpType::COUNT_MISSING; }

 private:
  XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                CudaMappedBuffers* mappedBuffers,
                                const EvaluatedDepOpMap& dependencyResults) final;
};

class AggMinOp : public AggOp {
 public:
  AggMinOp(const XformShPtr& prntXform,
           const std::string& inputAttrName,
           const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
           std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputAttrName, dataLayout, visitedInputs) {}
  ~AggMinOp() {}
  OpType getOpType() const final { return OpType::MIN; }

 private:
  XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                CudaMappedBuffers* mappedBuffers,
                                const EvaluatedDepOpMap& dependencyResults) final;
};

class AggMaxOp : public AggOp {
 public:
  AggMaxOp(const XformShPtr& prntXform,
           const std::string& inputAttrName,
           const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
           std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputAttrName, dataLayout, visitedInputs) {}
  ~AggMaxOp() {}
  OpType getOpType() const final { return OpType::MAX; }

 private:
  XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                CudaMappedBuffers* mappedBuffers,
                                const EvaluatedDepOpMap& dependencyResults) final;
};

class AggSumOp : public AggOp {
 public:
  AggSumOp(const XformShPtr& prntXform,
           const std::string& inputAttrName,
           const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
           std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggOp(prntXform, inputAttrName, dataLayout, visitedInputs) {}
  ~AggSumOp() {}
  OpType getOpType() const final { return OpType::SUM; }

 private:
  XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                CudaMappedBuffers* mappedBuffers,
                                const EvaluatedDepOpMap& dependencyResults) final;
};

class AggAvgOp : public AggDepOp {
 public:
  AggAvgOp(const XformShPtr& prntXform,
           const std::string& inputAttrName,
           const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
           std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggDepOp(prntXform, inputAttrName, dataLayout, visitedInputs) {}
  ~AggAvgOp() {}
  OpType getOpType() const final { return OpType::AVG; }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

 private:
  static const DepOpDefsMap depoutputs;

  XformOp::EvalResult _evaluate(const std::string& evaluatorName,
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
      : AggDepOp(prntXform, inputAttrName, dataLayout, visitedInputs) {}
  ~AggSqDiffSumOp() {}
  OpType getOpType() const final { return OpType::SQDIFFSUM; }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

 private:
  static const DepOpDefsMap depoutputs;

  XformOp::EvalResult _evaluate(const std::string& evaluatorName,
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
      : AggDepOp(prntXform, inputAttrName, dataLayout, visitedInputs) {}
  virtual ~AggVarianceOp() {}
  virtual OpType getOpType() const { return OpType::VARIANCE; }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

 protected:
  static const DepOpDefsMap depoutputs;

 private:
  XformOp::EvalResult _evaluate(const std::string& evaluatorName,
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
  XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                CudaMappedBuffers* mappedBuffers,
                                const EvaluatedDepOpMap& dependencyResults) final;
};

class AggStdDevOp : public AggDepOp {
 public:
  AggStdDevOp(const XformShPtr& prntXform,
              const std::string& inputAttrName,
              const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
              std::shared_ptr<std::unordered_set<std::string>>& visitedInputs)
      : AggDepOp(prntXform, inputAttrName, dataLayout, visitedInputs) {}
  ~AggStdDevOp() {}
  OpType getOpType() const final { return OpType::STDDEV; }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

 private:
  static const DepOpDefsMap depoutputs;

  XformOp::EvalResult _evaluate(const std::string& evaluatorName,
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
      : AggDepOp(prntXform, inputAttrName, dataLayout, visitedInputs) {}
  ~AggStdDevPOp() {}
  OpType getOpType() const final { return OpType::STDDEVP; }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

 private:
  static const DepOpDefsMap depoutputs;

  XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                CudaMappedBuffers* mappedBuffers,
                                const EvaluatedDepOpMap& dependencyResults) final;

  const DepOpMap* _getDependencyOps(const OpType* opType = nullptr) const final;
  const DepOpDefsMap* _getDepOpDefsMap() const final { return &depoutputs; }
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_AGGXFORMOP_H_
