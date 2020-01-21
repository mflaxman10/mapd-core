#pragma once

#include <unordered_map>
#include <unordered_set>

#ifdef HAVE_CUDA
#include <cuda.h>
#endif  // HAVE_CUDA

#include "GfxDriver/Resources/IndexBuffer.h"
#include "GfxDriver/Resources/IndirectDrawBuffer.h"
#include "GfxDriver/Resources/ShaderBlockLayout.h"
#include "GfxDriver/Resources/ShaderStorageBuffer.h"
#include "GfxDriver/Resources/VertexBuffer.h"
#include "QueryRenderer/Interop/CudaHandle.h"
#include "QueryRenderer/QueryDataLayout.h"
#include "QueryRenderer/Types.h"
#include "Shared/ShapeDrawData.h"

namespace QueryRenderer {

struct PolyTableByteData {
  ssize_t numVertBytes;
  ssize_t numLineLoopBytes;
  ssize_t numPolyBytes;
  ssize_t numBoundsBytes;
  ssize_t numDataBytes;
};

struct PolyTableDataInfo {
  size_t numVerts;
  size_t numLineLoops;
  size_t numPolys;
  size_t numBounds;
  size_t numDataBytes;

  PolyTableDataInfo()
      : numVerts(0), numLineLoops(0), numPolys(0), numBounds(0), numDataBytes(0) {}
};

struct PolyTableLayoutInfo {
  QueryDataLayoutShPtr vboLayout;
  QueryDataLayoutShPtr ssboLayout;
};

struct LineTableByteData {
  size_t numVertexBytes;
  size_t numIndexBytes;
  size_t numRowDataBytes;
  size_t numIndirectVertexBytes;
  size_t numIndirectIndexBytes;
};

struct LineTableDataInfo {
  size_t numVerts;
  size_t numIndices;
  size_t numLineSegments;
  size_t numDataBytes;

  LineTableDataInfo() : numVerts(0), numIndices(0), numLineSegments(0), numDataBytes(0) {}
};

class QueryBuffer {
 public:
  enum class BufType { QUERY_BUFFER = 0, QUERY_RESULT_BUFFER };

  explicit QueryBuffer(BufType type = BufType::QUERY_BUFFER);

  virtual ~QueryBuffer();

  virtual uint64_t getNumUsedBytes(
      const QueryDataLayoutShPtr& layoutPtr = nullptr) const {
    RUNTIME_EX_ASSERT(!layoutPtr,
                      "getNumUsedBytes() must take no arguments. Perhaps this function "
                      "was meant to be overridden by a "
                      "derived class");
    return _usedBytes;
  }
  uint64_t getNumBytes() const { return (_bufRsrc ? _bufRsrc->getNumBytes() : 0); }
  virtual void reset() { _usedBytes = 0; }

  BufType getType() const { return _type; }
  GfxDriver::ResourceType getResourceType() const {
    CHECK(_bufRsrc);
    return _bufRsrc->getResourceType();
  }

  GfxDriver::BufferWrapper* getBufferWrapper() const {
    CHECK(_bufRsrc);
    return _bufRsrc.get();
  }

  virtual GfxDriver::BufferAttrType getAttributeType(
      const std::string& attrName,
      const QueryDataLayoutShPtr& layoutPtr = nullptr) const {
    THROW_RUNTIME_EX("QueryBuffer::getAttributeType() is undefined for " +
                     std::to_string(static_cast<int>(getType())));
  }

  virtual GfxDriver::TypeGLSLShPtr getAttributeTypeGLSL(
      const std::string& attrName,
      const QueryDataLayoutShPtr& layoutPtr = nullptr) const {
    THROW_RUNTIME_EX("QueryBuffer::getAttributeTypeGLSL() is undefined for " +
                     std::to_string(static_cast<int>(getType())));
  }

#ifdef HAVE_CUDA
  CudaHandle getCudaHandleForCudaUse(const bool useAllAllocatedBytes = false);
  void unsetCudaHandleForRenderUse();

  CudaHandle getCudaHandlePreQuery(bool useAllAllocatedBytes = false);
#endif

  void updatePostQuery(uint64_t numUsedBytes);

  virtual void rebuild(uint64_t numBytes);

  virtual operator std::string() const;

 protected:
  GfxDriver::resource_ptr<GfxDriver::BufferWrapper> _bufRsrc;

  int32_t _getGpuId() const;
  void _setUsedBytes(uint64_t usedBytes) { _usedBytes = usedBytes; }
  std::string _printInfo() const;

#ifdef HAVE_CUDA
  void _initCudaGraphicsResource();
  void _removeCudaGraphicsResource();
  void _removeAllCudaGraphicsResources();
#endif

 private:
  BufType _type;
  bool _isActive;
  uint64_t _usedBytes;

#ifdef HAVE_CUDA
  CUdeviceptr _activeDevPtr;
  uint64_t _activeUsedBytes;

  std::unordered_map<CUcontext, CUgraphicsResource> _cudaResourceMap;
  std::unordered_set<CUgraphicsResource> _mappedCudaResources;

  CUgraphicsResource _getCudaGraphicsResource();

  void _mapCudaGraphicsResource(CUgraphicsResource& rsrc);
  void _unmapCudaGraphicsResource(const CUgraphicsResource& rsrc);
#endif  // HAVE_CUDA
};

class BaseQueryLayoutBuffer : public QueryBuffer {
 public:
  ~BaseQueryLayoutBuffer() override {}

  QueryDataLayoutShPtr getQueryDataLayout() const { return _queryDataLayoutPtr; }

 protected:
  explicit BaseQueryLayoutBuffer(
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER)
      : QueryBuffer(type) {}
  void setQueryDataLayout(const QueryDataLayoutShPtr& queryDataLayoutPtr) {
    _queryDataLayoutPtr = queryDataLayoutPtr;
  }
  void unsetQueryDataLayout() { _queryDataLayoutPtr = nullptr; }

 private:
  QueryDataLayoutShPtr _queryDataLayoutPtr;
};

template <typename BufferT, typename LayoutT = GfxDriver::BaseBufferLayout>
class QueryLayoutBuffer : public BaseQueryLayoutBuffer {
 public:
  explicit QueryLayoutBuffer(
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER)
      : BaseQueryLayoutBuffer(type) {}

  ~QueryLayoutBuffer() override {}

  uint64_t getNumUsedBytes(const QueryDataLayoutShPtr& layoutPtr = nullptr) const final {
    CHECK(_bufRsrc && (!layoutPtr || layoutPtr->hasBeenConverted()));
    return _getGLResource()->getLayoutManager().getNumUsedBytes(
        layoutPtr ? layoutPtr->getBufferLayout() : nullptr);
  }
  uint64_t getLayoutOffsetBytes(const QueryDataLayoutShPtr& layoutPtr = nullptr) const {
    CHECK(_bufRsrc && layoutPtr && layoutPtr->hasBeenConverted());
    return _getGLResource()
        ->getLayoutManager()
        .getBufferLayoutData(layoutPtr->getBufferLayout())
        .second;
  }

  void reset() final {
    QueryBuffer::reset();
    deleteAllQueryDataLayouts();
  }

  bool hasAttribute(const std::string& attrName, const QueryDataLayout* layoutPtr) const {
    CHECK(_bufRsrc && (!layoutPtr || layoutPtr->hasBeenConverted()));
    return _getGLResource()->getLayoutManager().hasAttribute(
        attrName, (layoutPtr ? layoutPtr->getBufferLayout() : nullptr));
  }

  // TODO(croot): Remove this method and use the pointer-based method above instead
  bool hasAttribute(const std::string& attrName,
                    const QueryDataLayoutShPtr& layoutPtr = nullptr) const {
    return hasAttribute(attrName, layoutPtr.get());
  }

  bool hasBufferLayout(const QueryDataLayoutShPtr& layoutPtr) const {
    CHECK(!layoutPtr || layoutPtr->hasBeenConverted());
    return _getGLResource()->getLayoutManager().hasBufferLayout(
        (layoutPtr ? layoutPtr->getBufferLayout() : nullptr));
  }

  GfxDriver::BufferAttrType getAttributeType(
      const std::string& attrName,
      const QueryDataLayoutShPtr& layoutPtr = nullptr) const final {
    CHECK(_bufRsrc && (!layoutPtr || layoutPtr->hasBeenConverted()));
    return _getGLResource()->getLayoutManager().getAttributeType(
        attrName, (layoutPtr ? layoutPtr->getBufferLayout() : nullptr));
  }

  GfxDriver::TypeGLSLShPtr getAttributeTypeGLSL(
      const std::string& attrName,
      const QueryDataLayoutShPtr& layoutPtr = nullptr) const final {
    CHECK(_bufRsrc && (!layoutPtr || layoutPtr->hasBeenConverted()));
    return _getGLResource()->getLayoutManager().getAttributeTypeGLSL(
        attrName, (layoutPtr ? layoutPtr->getBufferLayout() : nullptr));
  }

  void setBufferLayout(const std::shared_ptr<LayoutT>& bufferLayout,
                       uint64_t usedBytes,
                       uint64_t offsetBytes) {
    uint64_t bytesPerVertex = bufferLayout->getNumBytesPerItem();
    RUNTIME_EX_ASSERT(
        usedBytes % bytesPerVertex == 0,
        "QueryLayoutBuffer " + std::to_string(_getGpuId()) +
            ": Buffer layout bytes-per-vertex " + std::to_string(bytesPerVertex) +
            " does not align with the number of used bytes in the buffer: " +
            std::to_string(usedBytes) + ".");

    CHECK(_bufRsrc);
    _getGLResource()->getLayoutManager().replaceBufferLayoutAtOffset(
        bufferLayout, usedBytes, offsetBytes);
  }

  void create(void* data,
              const uint64_t numBytes,
              const std::shared_ptr<LayoutT>& layoutPtr) {
    CHECK(_bufRsrc);
    _getGLResource()->createWithLayout(data, numBytes, layoutPtr);
    _setUsedBytes(numBytes);
  }

  void setQueryDataLayout(const QueryDataLayoutShPtr& queryDataLayoutPtr,
                          size_t usedBytes = 0,
                          size_t offsetBytes = 0) {
    CHECK(queryDataLayoutPtr && getType() == QueryBuffer::BufType::QUERY_RESULT_BUFFER);
    BaseQueryLayoutBuffer::setQueryDataLayout(queryDataLayoutPtr);
    setBufferLayout(queryDataLayoutPtr->convertToBufferLayout(), usedBytes, offsetBytes);
  }

  void deleteAllQueryDataLayouts() {
    unsetQueryDataLayout();
    _getGLResource()->getLayoutManager().deleteAllBufferLayouts();
  }

 protected:
  BufferT* _getGLResource() const {
    CHECK(_bufRsrc);
    return dynamic_cast<BufferT*>(_bufRsrc.get());
  }
};

/**
 * QueryLayoutBuffer specialization for SSBOs
 */
template <>
void QueryLayoutBuffer<GfxDriver::ShaderStorageBuffer, GfxDriver::ShaderBlockLayout>::
    setQueryDataLayout(const QueryDataLayoutShPtr& queryDataLayoutPtr,
                       uint64_t usedBytes,
                       uint64_t offsetBytes);

class QueryVertexBuffer : public QueryLayoutBuffer<GfxDriver::VertexBuffer> {
 public:
  explicit QueryVertexBuffer(
      GfxDriver::ResourceManager& rsrcMgr,
      GfxDriver::BufferAccessType accessType = GfxDriver::BufferAccessType::kDeviceLocal,
      GfxDriver::BufferAccessFreq accessFreq = GfxDriver::BufferAccessFreq::kStatic,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryVertexBuffer(
      GfxDriver::ResourceManager& rsrcMgr,
      uint64_t numBytes,
      GfxDriver::BufferAccessType accessType = GfxDriver::BufferAccessType::kDeviceLocal,
      GfxDriver::BufferAccessFreq accessFreq = GfxDriver::BufferAccessFreq::kStatic,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  ~QueryVertexBuffer() override;

  GfxDriver::VertexBuffer* getVertexBufferPtr() const { return _getGLResource(); }

  int numVertices(const QueryDataLayoutShPtr& layoutPtr = nullptr) const {
    auto rsrc = getVertexBufferPtr();
    CHECK(!layoutPtr || layoutPtr->hasBeenConverted());
    return (rsrc ? rsrc->getLayoutManager().numItems(
                       layoutPtr ? layoutPtr->getBufferLayout() : nullptr)
                 : 0);
  }

 private:
  GfxDriver::ResourceManager& resource_mgr_;
  void _initBuffer(GfxDriver::BufferAccessType accessType,
                   GfxDriver::BufferAccessFreq accessFreq,
                   uint64_t numBytes = 0);
  void _destroyBuffer();
};

class QueryResultVertexBuffer : public QueryVertexBuffer {
 public:
  using base_buffer_type = QueryVertexBuffer;
  explicit QueryResultVertexBuffer(
      GfxDriver::ResourceManager& rsrcMgr,
      uint64_t numBytes,
      GfxDriver::BufferAccessType accessType = GfxDriver::BufferAccessType::kDeviceLocal,
      GfxDriver::BufferAccessFreq accessFreq = GfxDriver::BufferAccessFreq::kDynamic);

  ~QueryResultVertexBuffer() override;
};

class QueryIndexBuffer : public QueryBuffer {
 public:
  explicit QueryIndexBuffer(
      GfxDriver::ResourceManager& rsrcMgr,
      uint64_t numBytes,
      GfxDriver::IndexBufferDataType data_type =
          GfxDriver::IndexBufferDataType::kUnsignedInt,
      GfxDriver::BufferAccessType accessType = GfxDriver::BufferAccessType::kDeviceLocal,
      GfxDriver::BufferAccessFreq accessFreq = GfxDriver::BufferAccessFreq::kStatic,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryIndexBuffer(
      GfxDriver::ResourceManager& rsrcMgr,
      const std::vector<uint16_t>& items,
      GfxDriver::BufferAccessType accessType = GfxDriver::BufferAccessType::kDeviceLocal,
      GfxDriver::BufferAccessFreq accessFreq = GfxDriver::BufferAccessFreq::kStatic,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryIndexBuffer(
      GfxDriver::ResourceManager& rsrcMgr,
      const std::vector<uint32_t>& items,
      GfxDriver::BufferAccessType accessType = GfxDriver::BufferAccessType::kDeviceLocal,
      GfxDriver::BufferAccessFreq accessFreq = GfxDriver::BufferAccessFreq::kStatic,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  ~QueryIndexBuffer() override;

  GfxDriver::IndexBuffer* getIndexBufferPtr() const {
    CHECK(_bufRsrc);
    return dynamic_cast<GfxDriver::IndexBuffer*>(_bufRsrc.get());
  }

  int32_t numItems() const {
    auto rsrc = getIndexBufferPtr();
    return (rsrc ? rsrc->numItems() : 0);
  }

 private:
  GfxDriver::ResourceManager& resource_mgr_;
  void _initBuffer(GfxDriver::IndexBufferDataType data_type,
                   GfxDriver::BufferAccessType accessType,
                   GfxDriver::BufferAccessFreq accessFreq,
                   uint64_t numBytes);
  void _destroyBuffer();
};

class QueryResultIndexBuffer : public QueryIndexBuffer {
 public:
  using base_buffer_type = QueryIndexBuffer;
  explicit QueryResultIndexBuffer(
      GfxDriver::ResourceManager& rsrcMgr,
      uint64_t numBytes,
      GfxDriver::IndexBufferDataType data_type =
          GfxDriver::IndexBufferDataType::kUnsignedInt,
      GfxDriver::BufferAccessType accessType = GfxDriver::BufferAccessType::kDeviceLocal,
      GfxDriver::BufferAccessFreq accessFreq = GfxDriver::BufferAccessFreq::kDynamic);

  ~QueryResultIndexBuffer() override;
};

class QueryShaderStorageBuffer : public QueryLayoutBuffer<GfxDriver::ShaderStorageBuffer,
                                                          GfxDriver::ShaderBlockLayout> {
 public:
  explicit QueryShaderStorageBuffer(
      GfxDriver::ResourceManager& rsrcMgr,
      GfxDriver::BufferAccessType accessType = GfxDriver::BufferAccessType::kDeviceLocal,
      GfxDriver::BufferAccessFreq accessFreq = GfxDriver::BufferAccessFreq::kStatic,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryShaderStorageBuffer(
      GfxDriver::ResourceManager& rsrcMgr,
      uint64_t numBytes,
      GfxDriver::BufferAccessType accessType = GfxDriver::BufferAccessType::kDeviceLocal,
      GfxDriver::BufferAccessFreq accessFreq = GfxDriver::BufferAccessFreq::kStatic,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  ~QueryShaderStorageBuffer() override;

  GfxDriver::ShaderStorageBuffer* getShaderStorageBufferPtr() const {
    CHECK(_bufRsrc);
    return dynamic_cast<GfxDriver::ShaderStorageBuffer*>(_bufRsrc.get());
  }

 private:
  GfxDriver::ResourceManager& resource_mgr_;
  void _initBuffer(GfxDriver::BufferAccessType accessType,
                   GfxDriver::BufferAccessFreq accessFreq,
                   uint64_t numBytes = 0);
  void _destroyBuffer();
};

class QueryResultShaderStorageBuffer : public QueryShaderStorageBuffer {
 public:
  using base_buffer_type = QueryShaderStorageBuffer;
  explicit QueryResultShaderStorageBuffer(
      GfxDriver::ResourceManager& rsrcMgr,
      uint64_t numBytes,
      GfxDriver::BufferAccessType accessType = GfxDriver::BufferAccessType::kDeviceLocal,
      GfxDriver::BufferAccessFreq accessFreq = GfxDriver::BufferAccessFreq::kDynamic);

  ~QueryResultShaderStorageBuffer() override;
};

class QueryIndirectVbo : public QueryBuffer {
 public:
  explicit QueryIndirectVbo(
      GfxDriver::ResourceManager& rsrcMgr,
      uint64_t numBytes,
      GfxDriver::BufferAccessType accessType = GfxDriver::BufferAccessType::kDeviceLocal,
      GfxDriver::BufferAccessFreq accessFreq = GfxDriver::BufferAccessFreq::kStatic,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryIndirectVbo(
      GfxDriver::ResourceManager& rsrcMgr,
      const std::vector<GfxDriver::IndirectDrawVertexData>& items,
      GfxDriver::BufferAccessType accessType = GfxDriver::BufferAccessType::kDeviceLocal,
      GfxDriver::BufferAccessFreq accessFreq = GfxDriver::BufferAccessFreq::kStatic,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  ~QueryIndirectVbo() override;

  GfxDriver::IndirectDrawVertexBuffer* getIndirectVboPtr() const {
    CHECK(_bufRsrc);
    return dynamic_cast<GfxDriver::IndirectDrawVertexBuffer*>(_bufRsrc.get());
  }

  uint32_t numItems() const {
    auto rsrc = getIndirectVboPtr();
    return (rsrc ? rsrc->numItems() : 0);
  }

 private:
  GfxDriver::ResourceManager& resource_mgr_;
  void _initBuffer(GfxDriver::BufferAccessType accessType,
                   GfxDriver::BufferAccessFreq accessFreq,
                   uint64_t numBytes);
  void _destroyBuffer();
};

class QueryResultIndirectVbo : public QueryIndirectVbo {
 public:
  using base_buffer_type = QueryIndirectVbo;
  explicit QueryResultIndirectVbo(
      GfxDriver::ResourceManager& rsrcMgr,
      uint64_t numBytes,
      GfxDriver::BufferAccessType accessType = GfxDriver::BufferAccessType::kDeviceLocal,
      GfxDriver::BufferAccessFreq accessFreq = GfxDriver::BufferAccessFreq::kDynamic);

  ~QueryResultIndirectVbo() override;
};

class QueryIndirectIbo : public QueryBuffer {
 public:
  explicit QueryIndirectIbo(
      GfxDriver::ResourceManager& rsrcMgr,
      uint64_t numBytes,
      GfxDriver::BufferAccessType accessType = GfxDriver::BufferAccessType::kDeviceLocal,
      GfxDriver::BufferAccessFreq accessFreq = GfxDriver::BufferAccessFreq::kStatic,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryIndirectIbo(
      GfxDriver::ResourceManager& rsrcMgr,
      const std::vector<GfxDriver::IndirectDrawIndexData>& items,
      GfxDriver::BufferAccessType accessType = GfxDriver::BufferAccessType::kDeviceLocal,
      GfxDriver::BufferAccessFreq accessFreq = GfxDriver::BufferAccessFreq::kStatic,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  ~QueryIndirectIbo() override;

  GfxDriver::IndirectDrawIndexBuffer* getIndirectIboPtr() const {
    CHECK(_bufRsrc);
    return dynamic_cast<GfxDriver::IndirectDrawIndexBuffer*>(_bufRsrc.get());
  }

  uint32_t numItems() const {
    auto rsrc = getIndirectIboPtr();
    return (rsrc ? rsrc->numItems() : 0);
  }

 private:
  GfxDriver::ResourceManager& resource_mgr_;
  void _initBuffer(GfxDriver::BufferAccessType accessType,
                   GfxDriver::BufferAccessFreq accessFreq,
                   uint64_t numBytes);
  void _destroyBuffer();
};

class QueryResultIndirectIbo : public QueryIndirectIbo {
 public:
  using base_buffer_type = QueryIndirectIbo;
  explicit QueryResultIndirectIbo(
      GfxDriver::ResourceManager& rsrcMgr,
      uint64_t numBytes,
      GfxDriver::BufferAccessType accessType = GfxDriver::BufferAccessType::kDeviceLocal,
      GfxDriver::BufferAccessFreq accessFreq = GfxDriver::BufferAccessFreq::kDynamic);

  ~QueryResultIndirectIbo() override;
};

std::string to_string(const QueryBuffer::BufType value);

std::ostream& operator<<(std::ostream&, const QueryBuffer::BufType value);

}  // namespace QueryRenderer
