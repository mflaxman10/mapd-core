#ifndef GFXDRIVER_VERTEXARRAY_H_
#define GFXDRIVER_VERTEXARRAY_H_

#include <GfxDriver/Resources/Resource.h>
#include <GfxDriver/Types.h>

// for GL types while this class still uses them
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

class VertexArray : public Resource {
 public:
  explicit VertexArray(const DeviceContext& DeviceCtx);
  ~VertexArray() override;
  VertexArray() = delete;

  virtual uint32_t numVertices() const = 0;
  virtual uint32_t numIndices() const = 0;
  virtual uint32_t numInstances() const = 0;

  virtual bool isDirty() const = 0;
};

}  // namespace GfxDriver

#endif  // GFXDRIVER_VERTEXARRAY_H_
