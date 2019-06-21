#ifndef GFXDRIVER_PIPELINE_PRIMITIVEASSEMBLY_H_
#define GFXDRIVER_PIPELINE_PRIMITIVEASSEMBLY_H_

#include <GfxDriver/Resources/Resource.h>
#include <GfxDriver/Types.h>

// for GL types while this class still uses them
// see comment in GLVertexArray.h
// @TODO(se) tidy this up
#include <GfxDriver/Drivers/GL/Resources/Types.h>

#include <map>
#include <string>
#include <vector>

namespace GfxDriver {

using VboAttrToShaderAttrPair = std::pair<std::string, std::string>;
using VboAttrToShaderAttrList = std::vector<VboAttrToShaderAttrPair>;
using VboAndLayoutPair = std::pair<GL::GLVertexBufferShPtr, GL::GLBufferLayoutShPtr>;
using VboAndLayoutWkPair = std::pair<GL::GLVertexBufferWkPtr, GL::GLBufferLayoutWkPtr>;
using VboLayoutAttrToShaderAttrMap = std::map<VboAndLayoutPair, VboAttrToShaderAttrList>;

class PrimitiveAssembly {
 public:
  virtual ~PrimitiveAssembly() {}

  virtual void initialize(
      const std::string& resourceTrackingString,
      const VboLayoutAttrToShaderAttrMap& vboLayoutAttrToShaderAttrMap,
      const GL::GLIndexBufferShPtr& iboPtr = nullptr) = 0;

  virtual void initialize(const std::string& resourceTrackingString,
                          const VboLayoutAttrToShaderAttrMap& instancedAttrMap,
                          const VboLayoutAttrToShaderAttrMap& instancesAttrMap,
                          const uint32_t numInstancesPerAttr = 1,
                          const GL::GLIndexBufferShPtr& instancedIboPtr = nullptr) = 0;

  virtual uint32_t numVertices() const = 0;
  virtual uint32_t numIndices() const = 0;
  virtual uint32_t numInstances() const = 0;
  virtual bool isDirty() const = 0;

  // in GL this is called directly
  // for Vulkan, this object is passed to the PipelineBuilder
  virtual void bindGLVertexArray() = 0;
};

}  // namespace GfxDriver

#endif  // GFXDRIVER_PIPELINE_PRIMITIVEASSEMBLY_H_
