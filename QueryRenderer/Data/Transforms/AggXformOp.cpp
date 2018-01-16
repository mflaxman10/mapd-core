#include "AggXformOp.h"

#ifdef HAVE_CUDA
#include "../../Utils/CudaUtils.h"
#include "thrust/QueryDataThrustAggregator.h"
#endif  // HAVE_CUDA

#include <CudaMgr/CudaMgr.h>
#include <boost/algorithm/string.hpp>

namespace QueryRenderer {

using ::Rendering::GL::Resources::GLBufferLayoutShPtr;
using ::Rendering::GL::Resources::GLBufferLayoutType;

namespace {
void validateDataLayoutForThrust(const AggOp* currOp,
                                 const std::string& attr,
                                 const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout) {
  CHECK(currOp && dataLayout && dataLayout->hasAttribute(attr));

  switch (dataLayout->getLayoutType()) {
    case GLBufferLayoutType::INTERLEAVED: {
      auto& attrinfo = dataLayout->getAttributeInfo(attr);
      auto stride = static_cast<int>(dataLayout->getNumBytesPerItem());
      auto bytesz = attrinfo.typeInfo->numBytes();

      if (attrinfo.offset % bytesz != 0) {
        throw std::runtime_error("An invalid alignment of the data buffer containing the attribute \"" + attr +
                                 "\" exists. The attribute's GL type is: " + std::string(*attrinfo.typeInfo) +
                                 " which has a byte size of " + std::to_string(bytesz) +
                                 " which does not align with its offset " + std::to_string(attrinfo.offset) +
                                 " in the buffer. The offset must be divisible by the attribute's byte size.");
      }

      if (stride % bytesz != 0) {
        throw std::runtime_error("An invalid alignment of the data buffer containing the attribute \"" + attr +
                                 "\" exists. The attribute's GL type is: " + std::string(*attrinfo.typeInfo) +
                                 " which has a byte size of " + std::to_string(bytesz) +
                                 " which does not align with the stride: " + std::to_string(stride) +
                                 ". The stride must be divisible by the attribute's byte size.");
      }

      // NOTE: attrs in interleaved layouts are always retrieved in offset ascending order
      // when retrieved by ascending index
      int startoffset = 0;
      for (int i = 0; i < dataLayout->numAttributes(); ++i) {
        auto info = (*dataLayout)[i];
        auto numbytes = info.typeInfo->numBytes();
        auto bytediff = info.offset + info.typeInfo->numComponentBytes() - startoffset;
        if (bytediff > bytesz) {
          if (bytediff % bytesz != 0) {
            throw std::runtime_error(
                "An invalid alignment of the data buffer containing the attribute \"" + attr +
                "\" exists. The attribute's GL type is: " + std::string(*attrinfo.typeInfo) +
                " which has a byte size of " + std::to_string(bytesz) + " but it does not align with the attribute \"" +
                info.name + "\" which has an offset of " + std::to_string(info.offset) +
                " and a component byte size of " + std::to_string(info.typeInfo->numComponentBytes()) +
                " in the buffer. The offset must be divisible by the attribute's byte size.");
          }
        } else if (bytediff < bytesz) {
          CHECK_EQ((bytesz < numbytes ? numbytes % bytesz : bytesz % numbytes), 0)
              << "Invalid layout: " << attrinfo.name << ": " << std::string(*attrinfo.typeInfo) << ", " << info.name
              << ": " << std::string(*info.typeInfo);
        }

        startoffset += ((info.offset + numbytes - startoffset) / bytesz) * bytesz;
      }

      if (startoffset != stride) {
        std::vector<std::string> attrs;
        for (int i = 0; i < dataLayout->numAttributes(); ++i) {
          auto info = (*dataLayout)[i];
          attrs.push_back(info.name);
        }
        CHECK(false) << "Invalid layout: " << attrinfo.name << ": " << std::string(*attrinfo.typeInfo) << ", "
                     << ::boost::algorithm::join(attrs, ", ");
      }
    } break;
    case GLBufferLayoutType::SEQUENTIAL:
    case GLBufferLayoutType::CUSTOM:
      throw std::runtime_error("Data layouts of type " + to_string(dataLayout->getLayoutType()) +
                               " are not currently supported for aggregation operators.");
      break;
  }
}
}  // namespace

void AggOp::_validateInputs() {
  if (!_visitedInputs) {
    _visitedInputs.reset(new std::unordered_set<std::string>());
  }
  for (auto& input : _inputs) {
    if (_visitedInputs->find(input.attrName) == _visitedInputs->end()) {
      validateDataLayoutForThrust(this, input.attrName, input.dataLayout);
      _visitedInputs->insert(input.attrName);
    }
  }
}

/*********************** COUNT evaluation ***********************/
AnyDataType AggCountOp::_evaluate(const XformOp::BufferInfoMap& bufferInfo,
                                  const EvaluatedDepOpMap& dependencyResults) {
  CHECK_EQ(bufferInfo.size(), 1);
  auto itr = bufferInfo.begin();
#ifdef HAVE_CUDA
  try {
    if (itr->bufferDataMap.size()) {
      auto& cudaCtxVector = getCudaMgr()->getDeviceContexts();
      auto elemitr = itr->bufferDataMap.begin();
      checkCudaErrors(cuCtxSetCurrent(cudaCtxVector[elemitr->first]), __FILE__, __LINE__, elemitr->first);
      auto val = thrust::getColumnCount(elemitr->second.thrustDataPtr,
                                        elemitr->second.numbytes,
                                        elemitr->second.buf,
                                        elemitr->second.invalidKey,
                                        itr->attrName,
                                        itr->dataLayout);
      while (++elemitr != itr->bufferDataMap.end()) {
        checkCudaErrors(cuCtxSetCurrent(cudaCtxVector[elemitr->first]), __FILE__, __LINE__, elemitr->first);
        val += thrust::getColumnCount(elemitr->second.thrustDataPtr,
                                      elemitr->second.numbytes,
                                      elemitr->second.buf,
                                      elemitr->second.invalidKey,
                                      itr->attrName,
                                      itr->dataLayout);
      }
      return val;
    } else {
      return AnyDataType(QueryDataType::INT, 0);
    }
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) + ": Got an error during operator evaluation: " + err.what());
  }
#else
  CHECK(false) << "Not implemented yet";
  return AnyDataType(QueryDataType::INT, 0);
#endif  // HAVE_CUDA
}

/*********************** VALID evaluation ***********************/
AnyDataType AggValidOp::_evaluate(const XformOp::BufferInfoMap& bufferInfo,
                                  const EvaluatedDepOpMap& dependencyResults) {
  CHECK_EQ(bufferInfo.size(), 1);
  auto itr = bufferInfo.begin();
#ifdef HAVE_CUDA
  try {
    if (itr->bufferDataMap.size()) {
      auto& cudaCtxVector = getCudaMgr()->getDeviceContexts();
      auto elemitr = itr->bufferDataMap.begin();
      checkCudaErrors(cuCtxSetCurrent(cudaCtxVector[elemitr->first]), __FILE__, __LINE__, elemitr->first);
      auto val = thrust::getColumnValidCount(elemitr->second.thrustDataPtr,
                                             elemitr->second.numbytes,
                                             elemitr->second.buf,
                                             elemitr->second.invalidKey,
                                             itr->attrName,
                                             itr->dataLayout);
      while (++elemitr != itr->bufferDataMap.end()) {
        checkCudaErrors(cuCtxSetCurrent(cudaCtxVector[elemitr->first]), __FILE__, __LINE__, elemitr->first);
        val += thrust::getColumnValidCount(elemitr->second.thrustDataPtr,
                                           elemitr->second.numbytes,
                                           elemitr->second.buf,
                                           elemitr->second.invalidKey,
                                           itr->attrName,
                                           itr->dataLayout);
      }
      return val;
    } else {
      return AnyDataType(QueryDataType::INT, 0);
    }
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) + ": Got an error during operator evaluation: " + err.what());
  }
#else
  CHECK(false) << "Not implemented yet";
  return AnyDataType(QueryDataType::INT, 0);
#endif  // HAVE_CUDA
}

/*********************** MISSING evaluation ***********************/
AnyDataType AggMissingOp::_evaluate(const XformOp::BufferInfoMap& bufferInfo,
                                    const EvaluatedDepOpMap& dependencyResults) {
  CHECK_EQ(bufferInfo.size(), 1);
  auto itr = bufferInfo.begin();
#ifdef HAVE_CUDA
  try {
    if (itr->bufferDataMap.size()) {
      auto& cudaCtxVector = getCudaMgr()->getDeviceContexts();
      auto elemitr = itr->bufferDataMap.begin();
      checkCudaErrors(cuCtxSetCurrent(cudaCtxVector[elemitr->first]), __FILE__, __LINE__, elemitr->first);
      auto val = thrust::getColumnMissingCount(elemitr->second.thrustDataPtr,
                                               elemitr->second.numbytes,
                                               elemitr->second.buf,
                                               elemitr->second.invalidKey,
                                               itr->attrName,
                                               itr->dataLayout);
      while (++elemitr != itr->bufferDataMap.end()) {
        checkCudaErrors(cuCtxSetCurrent(cudaCtxVector[elemitr->first]), __FILE__, __LINE__, elemitr->first);
        val += thrust::getColumnMissingCount(elemitr->second.thrustDataPtr,
                                             elemitr->second.numbytes,
                                             elemitr->second.buf,
                                             elemitr->second.invalidKey,
                                             itr->attrName,
                                             itr->dataLayout);
      }
      return val;
    } else {
      return AnyDataType(QueryDataType::INT, 0);
    }
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) + ": Got an error during operator evaluation: " + err.what());
  }
#else
  CHECK(false) << "Not implemented yet";
  return AnyDataType(QueryDataType::INT, 0);
#endif  // HAVE_CUDA
}

/*********************** MIN evaluation ***********************/
AnyDataType AggMinOp::_evaluate(const XformOp::BufferInfoMap& bufferInfo, const EvaluatedDepOpMap& dependencyResults) {
  CHECK_EQ(bufferInfo.size(), 1);
  auto itr = bufferInfo.begin();
#ifdef HAVE_CUDA
  try {
    RUNTIME_EX_ASSERT(itr->bufferDataMap.size(),
                      std::string(*this) + ": There is no data from which to calculate the minimum.");
    auto& cudaCtxVector = getCudaMgr()->getDeviceContexts();
    auto elemitr = itr->bufferDataMap.begin();
    checkCudaErrors(cuCtxSetCurrent(cudaCtxVector[elemitr->first]), __FILE__, __LINE__, elemitr->first);
    auto val = thrust::getColumnMinimum(elemitr->second.thrustDataPtr,
                                        elemitr->second.numbytes,
                                        elemitr->second.buf,
                                        elemitr->second.invalidKey,
                                        itr->attrName,
                                        itr->dataLayout);
    while (++elemitr != itr->bufferDataMap.end()) {
      checkCudaErrors(cuCtxSetCurrent(cudaCtxVector[elemitr->first]), __FILE__, __LINE__, elemitr->first);
      val = std::min(val,
                     thrust::getColumnMinimum(elemitr->second.thrustDataPtr,
                                              elemitr->second.numbytes,
                                              elemitr->second.buf,
                                              elemitr->second.invalidKey,
                                              itr->attrName,
                                              itr->dataLayout));
    }
    return val;
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) + ": Got an error during operator evaluation: " + err.what());
  }
#else
  CHECK(false) << "Not implemented yet";
  return AnyDataType(QueryDataType::INT, 0);
#endif  // HAVE_CUDA
}

/*********************** MAX evaluation ***********************/
AnyDataType AggMaxOp::_evaluate(const XformOp::BufferInfoMap& bufferInfo, const EvaluatedDepOpMap& dependencyResults) {
  CHECK_EQ(bufferInfo.size(), 1);
  auto itr = bufferInfo.begin();
#ifdef HAVE_CUDA
  try {
    RUNTIME_EX_ASSERT(itr->bufferDataMap.size(),
                      std::string(*this) + ": There is no data from which to calculate the minimum.");
    auto& cudaCtxVector = getCudaMgr()->getDeviceContexts();
    auto elemitr = itr->bufferDataMap.begin();
    checkCudaErrors(cuCtxSetCurrent(cudaCtxVector[elemitr->first]), __FILE__, __LINE__, elemitr->first);
    auto val = thrust::getColumnMaximum(elemitr->second.thrustDataPtr,
                                        elemitr->second.numbytes,
                                        elemitr->second.buf,
                                        elemitr->second.invalidKey,
                                        itr->attrName,
                                        itr->dataLayout);
    while (++elemitr != itr->bufferDataMap.end()) {
      checkCudaErrors(cuCtxSetCurrent(cudaCtxVector[elemitr->first]), __FILE__, __LINE__, elemitr->first);
      val = std::max(val,
                     thrust::getColumnMaximum(elemitr->second.thrustDataPtr,
                                              elemitr->second.numbytes,
                                              elemitr->second.buf,
                                              elemitr->second.invalidKey,
                                              itr->attrName,
                                              itr->dataLayout));
    }
    return val;
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) + ": Got an error during operator evaluation: " + err.what());
  }
#else
  CHECK(false) << "Not implemented yet";
  return AnyDataType(QueryDataType::INT, 0);
#endif  // HAVE_CUDA
}

/*********************** SUM evaluation ***********************/
AnyDataType AggSumOp::_evaluate(const XformOp::BufferInfoMap& bufferInfo, const EvaluatedDepOpMap& dependencyResults) {
  CHECK_EQ(bufferInfo.size(), 1);
  auto itr = bufferInfo.begin();
#ifdef HAVE_CUDA
  try {
    if (itr->bufferDataMap.size()) {
      auto& cudaCtxVector = getCudaMgr()->getDeviceContexts();
      auto elemitr = itr->bufferDataMap.begin();
      checkCudaErrors(cuCtxSetCurrent(cudaCtxVector[elemitr->first]), __FILE__, __LINE__, elemitr->first);
      auto val = thrust::getColumnSum(elemitr->second.thrustDataPtr,
                                      elemitr->second.numbytes,
                                      elemitr->second.buf,
                                      elemitr->second.invalidKey,
                                      itr->attrName,
                                      itr->dataLayout);
      while (++elemitr != itr->bufferDataMap.end()) {
        checkCudaErrors(cuCtxSetCurrent(cudaCtxVector[elemitr->first]), __FILE__, __LINE__, elemitr->first);
        val += thrust::getColumnSum(elemitr->second.thrustDataPtr,
                                    elemitr->second.numbytes,
                                    elemitr->second.buf,
                                    elemitr->second.invalidKey,
                                    itr->attrName,
                                    itr->dataLayout);
      }
      return val;
    } else {
      return AnyDataType(QueryDataType::INT, 0);
    }
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) + ": Got an error during operator evaluation: " + err.what());
  }
#else
  CHECK(false) << "Not implemented yet";
  return AnyDataType(QueryDataType::INT, 0);
#endif  // HAVE_CUDA
}

/*********************** AVG evaluation ***********************/
AnyDataType AggAvgOp::_evaluate(const XformOp::BufferInfoMap& bufferInfo, const EvaluatedDepOpMap& dependencyResults) {
  auto cntitr = dependencyResults.find(depoutputs.at(OpType::COUNT));
  auto sumitr = dependencyResults.find(depoutputs.at(OpType::SUM));
  CHECK(cntitr != dependencyResults.end());
  CHECK(sumitr != dependencyResults.end());
  switch (sumitr->second.getType()) {
    case QueryDataType::INT:
    case QueryDataType::UINT:
    case QueryDataType::FLOAT:
      return AnyDataType(QueryDataType::FLOAT, sumitr->second.getVal<float>() / cntitr->second.getVal<float>());
    case QueryDataType::INT64:
    case QueryDataType::UINT64:
    case QueryDataType::DOUBLE:
      return AnyDataType(QueryDataType::DOUBLE, sumitr->second.getVal<double>() / cntitr->second.getVal<double>());
    default:
      THROW_RUNTIME_EX("The op \"" + getOpTypeAsStr() + "\" does not support data of type " +
                       to_string(sumitr->second.getType()) +
                       ". Only single-value types are currently supported for calculating averages.");
  }
}

/*********************** VARIANCE evaluation ***********************/
AnyDataType AggVarianceOp::_evaluate(const XformOp::BufferInfoMap& bufferInfo,
                                     const EvaluatedDepOpMap& dependencyResults) {
  CHECK_EQ(bufferInfo.size(), 1);
  auto itr = bufferInfo.begin();

  auto cntitr = dependencyResults.find(depoutputs.at(OpType::COUNT));
  auto avgitr = dependencyResults.find(depoutputs.at(OpType::AVG));
  CHECK(cntitr != dependencyResults.end());
  CHECK(avgitr != dependencyResults.end());

#ifdef HAVE_CUDA
  AnyDataType sqdiffsum(QueryDataType::INT, 0);
  if (itr->bufferDataMap.size()) {
    auto& cudaCtxVector = getCudaMgr()->getDeviceContexts();
    auto elemitr = itr->bufferDataMap.begin();
    checkCudaErrors(cuCtxSetCurrent(cudaCtxVector[elemitr->first]), __FILE__, __LINE__, elemitr->first);
    sqdiffsum = thrust::getColumnSqDiffSum(elemitr->second.thrustDataPtr,
                                           elemitr->second.numbytes,
                                           elemitr->second.buf,
                                           elemitr->second.invalidKey,
                                           itr->attrName,
                                           itr->dataLayout,
                                           avgitr->second);
    while (++elemitr != itr->bufferDataMap.end()) {
      checkCudaErrors(cuCtxSetCurrent(cudaCtxVector[elemitr->first]), __FILE__, __LINE__, elemitr->first);
      sqdiffsum += thrust::getColumnSqDiffSum(elemitr->second.thrustDataPtr,
                                              elemitr->second.numbytes,
                                              elemitr->second.buf,
                                              elemitr->second.invalidKey,
                                              itr->attrName,
                                              itr->dataLayout,
                                              avgitr->second);
    }
  }
#else
  CHECK(false) << "Not implemented yet.";
  AnyDataType sqdiffsum(QueryDataType::INT, 0);
#endif  // HAVE_CUDA

  switch (sqdiffsum.getType()) {
    case QueryDataType::FLOAT: {
      float val = sqdiffsum.getVal<float>() / (cntitr->second.getVal<float>() - 1);
      return AnyDataType(QueryDataType::FLOAT, val);
    } break;
    case QueryDataType::DOUBLE: {
      double val = sqdiffsum.getVal<double>() / (cntitr->second.getVal<double>() - 1);
      return AnyDataType(QueryDataType::DOUBLE, val);
    } break;
    default:
      CHECK(false) << "The op " + std::string(*this) + " does not support data of type " << sqdiffsum.getType()
                   << ". Only float and doubles are currently supported.";
  }

  return sqdiffsum;
}

/*********************** VARIANCEP evaluation ***********************/
AnyDataType AggVariancePOp::_evaluate(const XformOp::BufferInfoMap& bufferInfo,
                                      const EvaluatedDepOpMap& dependencyResults) {
  CHECK_EQ(bufferInfo.size(), 1);
  auto itr = bufferInfo.begin();

  auto cntitr = dependencyResults.find(depoutputs.at(OpType::COUNT));
  auto avgitr = dependencyResults.find(depoutputs.at(OpType::AVG));
  CHECK(cntitr != dependencyResults.end());
  CHECK(avgitr != dependencyResults.end());

#ifdef HAVE_CUDA
  AnyDataType sqdiffsum(QueryDataType::INT, 0);
  if (itr->bufferDataMap.size()) {
    auto& cudaCtxVector = getCudaMgr()->getDeviceContexts();
    auto elemitr = itr->bufferDataMap.begin();
    checkCudaErrors(cuCtxSetCurrent(cudaCtxVector[elemitr->first]), __FILE__, __LINE__, elemitr->first);
    sqdiffsum = thrust::getColumnSqDiffSum(elemitr->second.thrustDataPtr,
                                           elemitr->second.numbytes,
                                           elemitr->second.buf,
                                           elemitr->second.invalidKey,
                                           itr->attrName,
                                           itr->dataLayout,
                                           avgitr->second);
    while (++elemitr != itr->bufferDataMap.end()) {
      checkCudaErrors(cuCtxSetCurrent(cudaCtxVector[elemitr->first]), __FILE__, __LINE__, elemitr->first);
      sqdiffsum += thrust::getColumnSqDiffSum(elemitr->second.thrustDataPtr,
                                              elemitr->second.numbytes,
                                              elemitr->second.buf,
                                              elemitr->second.invalidKey,
                                              itr->attrName,
                                              itr->dataLayout,
                                              avgitr->second);
    }
  }
#else
  CHECK(false) << "Not implemented yet.";
  AnyDataType sqdiffsum(QueryDataType::INT, 0);
#endif  // HAVE_CUDA

  switch (sqdiffsum.getType()) {
    case QueryDataType::FLOAT: {
      float val = sqdiffsum.getVal<float>() / (cntitr->second.getVal<float>());
      return AnyDataType(QueryDataType::FLOAT, val);
    } break;
    case QueryDataType::DOUBLE: {
      double val = sqdiffsum.getVal<double>() / (cntitr->second.getVal<double>());
      return AnyDataType(QueryDataType::DOUBLE, val);
    } break;
    default:
      CHECK(false) << "The op " + std::string(*this) + " does not support data of type " << sqdiffsum.getType()
                   << ". Only float and doubles are currently supported.";
  }

  return sqdiffsum;
}

/*********************** STDDEV evaluation ***********************/
namespace {
AnyDataType evaluateStdDev(const XformOp* op, const AnyDataType& variance) {
  switch (variance.getType()) {
    case QueryDataType::FLOAT: {
      float val = sqrt(variance.getVal<float>());
      return AnyDataType(QueryDataType::FLOAT, val);
    } break;
    case QueryDataType::DOUBLE: {
      double val = sqrt(variance.getVal<double>());
      return AnyDataType(QueryDataType::DOUBLE, val);
    } break;
    default:
      CHECK(false) << "The op " + std::string(*op) + " does not support data of type " << variance.getType()
                   << ". Only float and doubles are currently supported.";
  }

  return variance;
}
}  // namespace

AnyDataType AggStdDevOp::_evaluate(const XformOp::BufferInfoMap& bufferInfo,
                                   const EvaluatedDepOpMap& dependencyResults) {
  auto varitr = dependencyResults.find(depoutputs.at(OpType::VARIANCE));
  CHECK(varitr != dependencyResults.end());
  return evaluateStdDev(this, varitr->second);
}

/*********************** STDDEVP evaluation ***********************/
AnyDataType AggStdDevPOp::_evaluate(const XformOp::BufferInfoMap& bufferInfo,
                                    const EvaluatedDepOpMap& dependencyResults) {
  auto varitr = dependencyResults.find(depoutputs.at(OpType::VARIANCEP));
  CHECK(varitr != dependencyResults.end());
  return evaluateStdDev(this, varitr->second);
}

/*********************** Operator Dependency Info ***********************/
namespace {

void validateInputDependency(const XformOp* op, const XformOpShPtr& depop) {
  CHECK(depop);
  auto depinfo = op->getRequiredDependencyInfo();
  const auto deptype = depop->getOpType();
  const auto inputs = depop->getInputAttrNames();
  std::for_each(inputs.begin(), inputs.end(), [&depinfo, &deptype](const auto& inputAttr) {
    auto itr = depinfo.find(inputAttr);
    CHECK(itr != depinfo.end());
    auto depitr = itr->second.find(deptype);
    CHECK(depitr != itr->second.end());
  });
}

XformOp::DepOpInfoMap generateInputDependencyInfo(const XformOp* op, const XformOp::DepOpDefsMap& depoutputs) {
  XformOp::OpTypeContainer ops;
  for (auto& depoutput : depoutputs) {
    ops.insert(depoutput.first);
  }
  const auto inputs = op->getInputAttrNames();
  XformOp::DepOpInfoMap rtn;
  for (const auto& input : inputs) {
    rtn.insert({input, ops});
  }
  return rtn;
}

void setInputDependency(XformOp* thisop,
                        const XformOp::DepOpDefsMap& depoutputs,
                        XformOp::DepOpMap& dependentOpsMap,
                        const XformOpShPtr& depop) {
  validateInputDependency(thisop, depop);
  auto itr = depoutputs.find(depop->getOpType());
  RUNTIME_EX_ASSERT(itr != depoutputs.end(),
                    "The operator " + std::string(*thisop) + " does not accept a dependency operator of type " +
                        to_string(depop->getOpType()));
  CHECK(dependentOpsMap.insert({itr->second, depop}).second);
}

}  // namespace

/*********************** AVERAGE dependency info ***********************/
const XformOp::DepOpDefsMap AggAvgOp::depoutputs = {{OpType::COUNT, "cntval"}, {OpType::SUM, "sumval"}};

XformOp::DepOpInfoMap AggAvgOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, depoutputs);
}

void AggAvgOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, depoutputs, _dependentOps, op);
}

const XformOp::DepOpMap* AggAvgOp::_getDependencyOps(const OpType* opType) const {
  if (!opType || *opType == OpType::COUNT) {
    auto output = depoutputs.at(OpType::COUNT);
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(
          std::piecewise_construct,
          std::forward_as_tuple(output),
          std::forward_as_tuple(new AggCountOp(_prntXform, getInputAttrName(), getInputAttrLayout(), _visitedInputs)));
    }
  }

  if (!opType || *opType == OpType::SUM) {
    auto output = depoutputs.at(OpType::SUM);
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(
          std::piecewise_construct,
          std::forward_as_tuple(output),
          std::forward_as_tuple(new AggSumOp(_prntXform, getInputAttrName(), getInputAttrLayout(), _visitedInputs)));
    }
  }

  return &_dependentOps;
}

/*********************** VARIANCE dependency info ***********************/
const XformOp::DepOpDefsMap AggVarianceOp::depoutputs = {{OpType::COUNT, "cntval"}, {OpType::AVG, "avgval"}};

XformOp::DepOpInfoMap AggVarianceOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, depoutputs);
}

void AggVarianceOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, depoutputs, _dependentOps, op);
}

const XformOp::DepOpMap* AggVarianceOp::_getDependencyOps(const OpType* opType) const {
  if (!opType || *opType == OpType::COUNT) {
    const auto& output = depoutputs.at(OpType::COUNT);
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(
          std::piecewise_construct,
          std::forward_as_tuple(output),
          std::forward_as_tuple(new AggCountOp(_prntXform, getInputAttrName(), getInputAttrLayout(), _visitedInputs)));
    }
  }

  if (!opType || *opType == OpType::AVG) {
    const auto& output = depoutputs.at(OpType::AVG);
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(
          std::piecewise_construct,
          std::forward_as_tuple(output),
          std::forward_as_tuple(new AggSumOp(_prntXform, getInputAttrName(), getInputAttrLayout(), _visitedInputs)));
    }
  }

  return &_dependentOps;
}

/*********************** STDDEV dependency info ***********************/
const XformOp::DepOpDefsMap AggStdDevOp::depoutputs = {{OpType::VARIANCE, "varval"}};

XformOp::DepOpInfoMap AggStdDevOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, depoutputs);
}

void AggStdDevOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, depoutputs, _dependentOps, op);
}

const XformOp::DepOpMap* AggStdDevOp::_getDependencyOps(const OpType* opType) const {
  if (!opType || *opType == OpType::VARIANCE) {
    const auto& output = depoutputs.at(OpType::VARIANCE);
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(std::piecewise_construct,
                            std::forward_as_tuple(output),
                            std::forward_as_tuple(new AggVarianceOp(
                                _prntXform, getInputAttrName(), getInputAttrLayout(), _visitedInputs)));
    }
  }
  return &_dependentOps;
}

/*********************** STDDEVP dependency info ***********************/
const XformOp::DepOpDefsMap AggStdDevPOp::depoutputs = {{OpType::VARIANCEP, "varval"}};

XformOp::DepOpInfoMap AggStdDevPOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, depoutputs);
}

void AggStdDevPOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, depoutputs, _dependentOps, op);
}

const XformOp::DepOpMap* AggStdDevPOp::_getDependencyOps(const OpType* opType) const {
  if (!opType || *opType == OpType::VARIANCEP) {
    const auto& output = depoutputs.at(OpType::VARIANCEP);
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(std::piecewise_construct,
                            std::forward_as_tuple(output),
                            std::forward_as_tuple(new AggVariancePOp(
                                _prntXform, getInputAttrName(), getInputAttrLayout(), _visitedInputs)));
    }
  }
  return &_dependentOps;
}

}  // namespace QueryRenderer
