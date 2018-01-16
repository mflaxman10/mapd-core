#ifndef QUERYRENDERER_XFORMOP_H_
#define QUERYRENDERER_XFORMOP_H_

#include "Types.h"
#include "Enums.h"
#include "../../Utils/AnyDataType.h"
#include "../../Interop/Types.h"
#include "../../Interop/QueryBuffer.h"
#include <Rendering/Renderer/GL/Resources/Types.h>
#include <vector>
#include <unordered_set>
#ifdef HAVE_CUDA
#include <thrust/device_ptr.h>
#endif  // HAVE_CUDA
#include <boost/noncopyable.hpp>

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

  struct InputInfo {
    const std::string attrName;
    const ::Rendering::GL::Resources::GLBufferLayoutShPtr dataLayout;

    InputInfo(const std::string& attr, const ::Rendering::GL::Resources::GLBufferLayoutShPtr& layout)
        : attrName(attr), dataLayout(layout) {}
  };

  struct InputByAttr {};
  struct InputByLayout {};
  typedef ::boost::multi_index_container<
      InputInfo,
      ::boost::multi_index::indexed_by<
          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::tag<InputByAttr>,
              ::boost::multi_index::member<InputInfo, const std::string, &InputInfo::attrName>>,
          ::boost::multi_index::hashed_non_unique<
              ::boost::multi_index::tag<InputByLayout>,
              ::boost::multi_index::
                  member<InputInfo, const ::Rendering::GL::Resources::GLBufferLayoutShPtr, &InputInfo::dataLayout>>>>
      InputMap;
  typedef InputMap::index<InputByAttr>::type InputMap_by_Input;
  typedef InputMap::index<InputByLayout>::type InputMap_by_Layout;

  struct BufferInfo {
    const std::string attrName;
    const ::Rendering::GL::Resources::GLBufferLayoutShPtr dataLayout;

    struct BufferData {
#ifdef HAVE_CUDA
      ::thrust::device_ptr<int8_t> thrustDataPtr;
#endif  // HAVE_CUDA
      const size_t numbytes;
      const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf;
      const std::shared_ptr<int64_t> invalidKey;
    };

    struct AddNewBufferData {
      AddNewBufferData(const size_t gpuIdx,
#ifdef HAVE_CUDA
                       const ::thrust::device_ptr<int8_t>& thrustPtr,
#endif
                       const size_t bytes,
                       const ::Rendering::GL::Resources::GLLayoutManagerBuffer* glbuf,
                       const std::shared_ptr<int64_t>& invalidKeyVal)
          : _gpuIdx(gpuIdx),
            _bufData({
#ifdef HAVE_CUDA
                thrustPtr,
#endif
                bytes,
                glbuf,
                invalidKeyVal}) {
      }

      void operator()(BufferInfo& bufInfo) {
        CHECK(bufInfo.bufferDataMap.find(_gpuIdx) == bufInfo.bufferDataMap.end());
        bufInfo.bufferDataMap.insert({_gpuIdx, _bufData});
      }

     private:
      const size_t _gpuIdx;
      const BufferData _bufData;
    };

    std::map<GpuId, BufferData> bufferDataMap;

    BufferInfo(const std::string& attr, const ::Rendering::GL::Resources::GLBufferLayoutShPtr& layout)
        : attrName(attr), dataLayout(layout) {}
  };

  struct BufferInfoByAttr {};
  typedef ::boost::multi_index_container<
      BufferInfo,
      ::boost::multi_index::indexed_by<::boost::multi_index::hashed_unique<
          ::boost::multi_index::tag<BufferInfoByAttr>,
          ::boost::multi_index::member<BufferInfo, const std::string, &BufferInfo::attrName>>>>
      BufferInfoMap;
  typedef BufferInfoMap::index<BufferInfoByAttr> BufferInfoMap_by_AttrName;

  struct CudaMappedBuffers : ::boost::noncopyable {
    typedef std::map<size_t, std::unordered_map<QueryBufferShPtr, CudaHandle>> CudaBufMap;
    CudaBufMap mapped_buffers;

    CudaMappedBuffers(const CudaMgr_Namespace::CudaMgr* cudaMgr, const RootCache* rootCache);
    ~CudaMappedBuffers();

    BufferInfoMap getCudaBuffersForInputs(const QueryDataTableShPtr& inputDataPtr, const InputMap& inputs);

   private:
#ifdef HAVE_CUDA
    CUcontext _currCudaCtx;
#endif  // HAVE_CUDA
    const CudaMgr_Namespace::CudaMgr* _cudaMgr;
    const RootCache* _rootCache;
  };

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
  XformOp(const XformShPtr& prntXform, const InputMap& inputs);

  XformOp(const XformShPtr& prntXform,
          const std::string& inputAttrName,
          const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout);

  XformOp(const XformShPtr& prntXform,
          const std::vector<std::string>& inputAttrNames,
          const std::vector<::Rendering::GL::Resources::GLBufferLayoutShPtr>& dataLayouts);

  const XformShPtr _prntXform;
  InputMap _inputs;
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
  XformDepOp(const XformShPtr& prntXform, const InputMap& inputs) : XformOp(prntXform, inputs) {}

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
