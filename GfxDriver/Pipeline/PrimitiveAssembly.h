#pragma once

#include <map>
#include <string>
#include <unordered_set>
#include <vector>

#include "GfxDriver/Resources/Resource.h"
#include "GfxDriver/Types.h"

// for GLBufferLayoutShPtr
#include "GfxDriver/Drivers/GL/Resources/Types.h"

namespace GfxDriver {

using VboAttrToShaderAttrPair = std::pair<std::string, std::string>;
using VboAttrToShaderAttrList = std::vector<VboAttrToShaderAttrPair>;
using VboAndLayoutPair = std::pair<Buffer*, GL::GLBufferLayoutShPtr>;
using VboLayoutAttrToShaderAttrMap = std::map<VboAndLayoutPair, VboAttrToShaderAttrList>;

class PrimitiveAssemblyDependency;

class PrimitiveAssembly {
 public:
  virtual ~PrimitiveAssembly();

  virtual uint32_t numVertices() const = 0;
  virtual uint32_t numIndices() const = 0;
  virtual uint32_t numInstances() const = 0;
  virtual bool isDirty() const = 0;
  virtual void markDirty() const = 0;

  // in GL this is called directly
  // for Vulkan, this object is passed to the PipelineBuilder
  virtual void bindGLVertexArray() = 0;

  void addDependency(PrimitiveAssemblyDependency* dependency);
  void removeDependency(PrimitiveAssemblyDependency* dependency);

 private:
  std::unordered_set<PrimitiveAssemblyDependency*> dependencies_;
};

}  // namespace GfxDriver
