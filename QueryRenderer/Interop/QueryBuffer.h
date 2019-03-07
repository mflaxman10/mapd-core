#ifndef QUERYRENDERER_INTEROP_QUERYBUFFER_H_
#define QUERYRENDERER_INTEROP_QUERYBUFFER_H_

#include <GfxDriver/Drivers/GL/Resources/GLIndexBuffer.h>
#include <GfxDriver/Drivers/GL/Resources/GLIndirectDrawBuffer.h>
#include <GfxDriver/Drivers/GL/Resources/GLShaderStorageBuffer.h>
#include <GfxDriver/Drivers/GL/Resources/GLVertexBuffer.h>
#include "../QueryDataLayout.h"
#include "../Types.h"

#ifdef HAVE_CUDA
#include <cuda.h>
#endif  // HAVE_CUDA

#include <unordered_map>
#include <unordered_set>

namespace QueryRenderer {

struct CudaHandle {
  void* handle;
  uint64_t numBytes;
  bool mapped;

  CudaHandle() : handle(nullptr), numBytes(0), mapped(false) {}
  explicit CudaHandle(void* handle, const uint64_t numBytes, const bool mapped)
      : handle(handle), numBytes(numBytes), mapped(mapped) {}
};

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

struct PolyCudaHandles {
  CudaHandle verts;
  CudaHandle lineDrawStruct;
  CudaHandle polyDrawStruct;
  CudaHandle boundsDrawStruct;
  CudaHandle perRowData;

  PolyCudaHandles() {}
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

struct LineCudaHandles {
  CudaHandle verts;
  CudaHandle lineDrawStruct;
  CudaHandle perRowData;

  LineCudaHandles() {}
};

// extra data passed to poly cache
using RowsAndPolysPerRenderGroup = std::map<int, std::pair<int, int>>;
using RowsAndPolysPerRenderGroupUqPtr = std::unique_ptr<RowsAndPolysPerRenderGroup>;
using FirstVertPerRow = std::vector<size_t>;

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
  ::GfxDriver::GL::GLResourceType getGLResourceType() const {
    CHECK(_bufRsrc);
    return _bufRsrc->getResourceType();
  }

  ::GfxDriver::GL::GLBaseBufferShPtr getGLBufferPtr() const {
    CHECK(_bufRsrc);
    return _bufRsrc;
  }

  virtual ::GfxDriver::GL::GLBufferAttrType getAttributeType(
      const std::string& attrName,
      const QueryDataLayoutShPtr& layoutPtr = nullptr) const {
    THROW_RUNTIME_EX("QueryBuffer::getAttributeType() is undefined for " +
                     std::to_string(static_cast<int>(getType())));
  }

  virtual ::GfxDriver::GL::TypeGLShPtr getAttributeTypeGL(
      const std::string& attrName,
      const QueryDataLayoutShPtr& layoutPtr = nullptr) const {
    THROW_RUNTIME_EX("QueryBuffer::getAttributeTypeGL() is undefined for " +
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
  GfxDriver::GL::GLBaseBufferShPtr _bufRsrc;

  int32_t _getGpuId() const;
  void _setUsedBytes(uint64_t usedBytes) { _usedBytes = usedBytes; }
  std::string _printInfo() const;

#ifdef HAVE_CUDA
  void _initCudaGraphicsResource();
  void _removeCudaGraphicsResource();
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
  void _unmapCudaGraphicsResource(CUgraphicsResource& rsrc);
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

template <typename GLBufferType,
          typename GLLayoutType = ::GfxDriver::GL::GLBaseBufferLayout>
class QueryLayoutBuffer : public BaseQueryLayoutBuffer {
 public:
  explicit QueryLayoutBuffer(
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER)
      : BaseQueryLayoutBuffer(type) {}

  ~QueryLayoutBuffer() override {}

  uint64_t getNumUsedBytes(const QueryDataLayoutShPtr& layoutPtr = nullptr) const final {
    CHECK(_bufRsrc && (!layoutPtr || layoutPtr->hasBeenConverted()));
    return _getGLResource()->getNumUsedBytes(layoutPtr ? layoutPtr->getBufferLayout()
                                                       : nullptr);
  }
  uint64_t getLayoutOffsetBytes(const QueryDataLayoutShPtr& layoutPtr = nullptr) const {
    CHECK(_bufRsrc && layoutPtr && layoutPtr->hasBeenConverted());
    return _getGLResource()->getBufferLayoutData(layoutPtr->getBufferLayout()).second;
  }

  void reset() final {
    QueryBuffer::reset();
    deleteAllQueryDataLayouts();
  }

  bool hasAttribute(const std::string& attrName, const QueryDataLayout* layoutPtr) const {
    CHECK(_bufRsrc && (!layoutPtr || layoutPtr->hasBeenConverted()));
    return _getGLResource()->hasAttribute(
        attrName, (layoutPtr ? layoutPtr->getBufferLayout() : nullptr));
  }

  // TODO(croot): Remove this method and use the pointer-based method above instead
  bool hasAttribute(const std::string& attrName,
                    const QueryDataLayoutShPtr& layoutPtr = nullptr) const {
    return hasAttribute(attrName, layoutPtr.get());
  }

  bool hasBufferLayout(const QueryDataLayoutShPtr& layoutPtr) const {
    CHECK(!layoutPtr || layoutPtr->hasBeenConverted());
    return _getGLResource()->hasBufferLayout(
        (layoutPtr ? layoutPtr->getBufferLayout() : nullptr));
  }

  ::GfxDriver::GL::GLBufferAttrType getAttributeType(
      const std::string& attrName,
      const QueryDataLayoutShPtr& layoutPtr = nullptr) const final {
    CHECK(_bufRsrc && (!layoutPtr || layoutPtr->hasBeenConverted()));
    return _getGLResource()->getAttributeType(
        attrName, (layoutPtr ? layoutPtr->getBufferLayout() : nullptr));
  }

  ::GfxDriver::GL::TypeGLShPtr getAttributeTypeGL(
      const std::string& attrName,
      const QueryDataLayoutShPtr& layoutPtr = nullptr) const final {
    CHECK(_bufRsrc && (!layoutPtr || layoutPtr->hasBeenConverted()));
    return _getGLResource()->getAttributeTypeGL(
        attrName, (layoutPtr ? layoutPtr->getBufferLayout() : nullptr));
  }

  void setBufferLayout(const std::shared_ptr<GLLayoutType>& bufferLayout,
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
    _getGLResource()->replaceBufferLayoutAtOffset(bufferLayout, usedBytes, offsetBytes);
  }

  void create(void* data,
              const uint64_t numBytes,
              const std::shared_ptr<GLLayoutType>& layoutPtr) {
    CHECK(_bufRsrc);
    _getGLResource()->create(data, numBytes, layoutPtr);
    _setUsedBytes(numBytes);
  }

  void setQueryDataLayout(const bool useInt64,
                          const QueryDataLayoutShPtr& queryDataLayoutPtr,
                          size_t usedBytes = 0,
                          size_t offsetBytes = 0) {
    CHECK(queryDataLayoutPtr && getType() == QueryBuffer::BufType::QUERY_RESULT_BUFFER);
    BaseQueryLayoutBuffer::setQueryDataLayout(queryDataLayoutPtr);
    setBufferLayout(
        queryDataLayoutPtr->convertToBufferLayout(useInt64), usedBytes, offsetBytes);
  }

  void deleteAllQueryDataLayouts() {
    unsetQueryDataLayout();
    _getGLResource()->deleteAllBufferLayouts();
  }

 protected:
  std::shared_ptr<GLBufferType> _getGLResource() const {
    CHECK(_bufRsrc);
    return std::dynamic_pointer_cast<GLBufferType>(_bufRsrc);
  }
};

/**
 * QueryLayoutBuffer specialization for SSBOs
 */
template <>
void QueryLayoutBuffer<::GfxDriver::GL::GLShaderStorageBuffer,
                       ::GfxDriver::GL::GLShaderBlockLayout>::
    setQueryDataLayout(const bool useInt64,
                       const QueryDataLayoutShPtr& queryDataLayoutPtr,
                       uint64_t usedBytes,
                       uint64_t offsetBytes);

class QueryVertexBuffer : public QueryLayoutBuffer<::GfxDriver::GL::GLVertexBuffer> {
 public:
  explicit QueryVertexBuffer(
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryVertexBuffer(
      ::GfxDriver::GL::GLResourceManager& rsrcMgr,
      ::GfxDriver::GL::BufferAccessType accessType =
          ::GfxDriver::GL::BufferAccessType::DEVICE_LOCAL,
      ::GfxDriver::GL::BufferAccessFreq accessFreq =
          ::GfxDriver::GL::BufferAccessFreq::STATIC,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryVertexBuffer(
      ::GfxDriver::GL::GLResourceManager& rsrcMgr,
      uint64_t numBytes,
      ::GfxDriver::GL::BufferAccessType accessType =
          ::GfxDriver::GL::BufferAccessType::DEVICE_LOCAL,
      ::GfxDriver::GL::BufferAccessFreq accessFreq =
          ::GfxDriver::GL::BufferAccessFreq::STATIC,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  ~QueryVertexBuffer() override;

  ::GfxDriver::GL::GLVertexBufferShPtr getGLVertexBufferPtr() const {
    return _getGLResource();
  }

  int numVertices(const QueryDataLayoutShPtr& layoutPtr = nullptr) const {
    auto rsrc = getGLVertexBufferPtr();
    CHECK(!layoutPtr || layoutPtr->hasBeenConverted());
    return (rsrc ? rsrc->numVertices(layoutPtr ? layoutPtr->getBufferLayout() : nullptr)
                 : 0);
  }

 private:
  void _initBuffer(::GfxDriver::GL::GLResourceManager& rsrcMgr,
                   ::GfxDriver::GL::BufferAccessType accessType,
                   ::GfxDriver::GL::BufferAccessFreq accessFreq,
                   uint64_t numBytes = 0);
};

class QueryResultVertexBuffer : public QueryVertexBuffer {
 public:
  using base_buffer_type = QueryVertexBuffer;
  explicit QueryResultVertexBuffer(::GfxDriver::GL::GLResourceManager& rsrcMgr,
                                   uint64_t numBytes,
                                   ::GfxDriver::GL::BufferAccessType accessType =
                                       ::GfxDriver::GL::BufferAccessType::DEVICE_LOCAL,
                                   ::GfxDriver::GL::BufferAccessFreq accessFreq =
                                       ::GfxDriver::GL::BufferAccessFreq::DYNAMIC);

  ~QueryResultVertexBuffer() override;
};

class QueryIndexBuffer : public QueryBuffer {
 public:
  explicit QueryIndexBuffer(
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryIndexBuffer(
      ::GfxDriver::GL::GLResourceManager& rsrcMgr,
      uint64_t numBytes,
      ::GfxDriver::GL::GLIndexBuffer::IndexType indexType =
          ::GfxDriver::GL::GLIndexBuffer::IndexType::UNSIGNED_INT,
      ::GfxDriver::GL::BufferAccessType accessType =
          ::GfxDriver::GL::BufferAccessType::DEVICE_LOCAL,
      ::GfxDriver::GL::BufferAccessFreq accessFreq =
          ::GfxDriver::GL::BufferAccessFreq::STATIC,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryIndexBuffer(
      ::GfxDriver::GL::GLResourceManager& rsrcMgr,
      const std::vector<uint16_t>& items,
      ::GfxDriver::GL::BufferAccessType accessType =
          ::GfxDriver::GL::BufferAccessType::DEVICE_LOCAL,
      ::GfxDriver::GL::BufferAccessFreq accessFreq =
          ::GfxDriver::GL::BufferAccessFreq::STATIC,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryIndexBuffer(
      ::GfxDriver::GL::GLResourceManager& rsrcMgr,
      const std::vector<uint32_t>& items,
      ::GfxDriver::GL::BufferAccessType accessType =
          ::GfxDriver::GL::BufferAccessType::DEVICE_LOCAL,
      ::GfxDriver::GL::BufferAccessFreq accessFreq =
          ::GfxDriver::GL::BufferAccessFreq::STATIC,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  ~QueryIndexBuffer() override;

  ::GfxDriver::GL::GLIndexBufferShPtr getGLIndexBufferPtr() const {
    CHECK(_bufRsrc);
    return std::dynamic_pointer_cast<::GfxDriver::GL::GLIndexBuffer>(_bufRsrc);
  }

  int32_t numItems() const {
    auto rsrc = getGLIndexBufferPtr();
    return (rsrc ? rsrc->numItems() : 0);
  }

 private:
  void _initBuffer(::GfxDriver::GL::GLResourceManager& rsrcMgr,
                   ::GfxDriver::GL::GLIndexBuffer::IndexType indexType,
                   ::GfxDriver::GL::BufferAccessType accessType,
                   ::GfxDriver::GL::BufferAccessFreq accessFreq,
                   uint64_t numBytes);
};

class QueryResultIndexBuffer : public QueryIndexBuffer {
 public:
  using base_buffer_type = QueryIndexBuffer;
  explicit QueryResultIndexBuffer(
      ::GfxDriver::GL::GLResourceManager& rsrcMgr,
      uint64_t numBytes,
      ::GfxDriver::GL::GLIndexBuffer::IndexType indexType =
          ::GfxDriver::GL::GLIndexBuffer::IndexType::UNSIGNED_INT,
      ::GfxDriver::GL::BufferAccessType accessType =
          ::GfxDriver::GL::BufferAccessType::DEVICE_LOCAL,
      ::GfxDriver::GL::BufferAccessFreq accessFreq =
          ::GfxDriver::GL::BufferAccessFreq::DYNAMIC);

  ~QueryResultIndexBuffer() override;
};

class QueryShaderStorageBuffer
    : public QueryLayoutBuffer<::GfxDriver::GL::GLShaderStorageBuffer,
                               ::GfxDriver::GL::GLShaderBlockLayout> {
 public:
  explicit QueryShaderStorageBuffer(
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryShaderStorageBuffer(
      ::GfxDriver::GL::GLResourceManager& rsrcMgr,
      ::GfxDriver::GL::BufferAccessType accessType =
          ::GfxDriver::GL::BufferAccessType::DEVICE_LOCAL,
      ::GfxDriver::GL::BufferAccessFreq accessFreq =
          ::GfxDriver::GL::BufferAccessFreq::STATIC,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryShaderStorageBuffer(
      ::GfxDriver::GL::GLResourceManager& rsrcMgr,
      uint64_t numBytes,
      ::GfxDriver::GL::BufferAccessType accessType =
          ::GfxDriver::GL::BufferAccessType::DEVICE_LOCAL,
      ::GfxDriver::GL::BufferAccessFreq accessFreq =
          ::GfxDriver::GL::BufferAccessFreq::STATIC,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  ~QueryShaderStorageBuffer() override;

  ::GfxDriver::GL::GLShaderStorageBufferShPtr getGLShaderStorageBufferPtr() const {
    CHECK(_bufRsrc);
    return std::dynamic_pointer_cast<::GfxDriver::GL::GLShaderStorageBuffer>(_bufRsrc);
  }

 private:
  void _initBuffer(::GfxDriver::GL::GLResourceManager& rsrcMgr,
                   ::GfxDriver::GL::BufferAccessType accessType,
                   ::GfxDriver::GL::BufferAccessFreq accessFreq,
                   uint64_t numBytes = 0);
};

class QueryResultShaderStorageBuffer : public QueryShaderStorageBuffer {
 public:
  using base_buffer_type = QueryShaderStorageBuffer;
  explicit QueryResultShaderStorageBuffer(
      ::GfxDriver::GL::GLResourceManager& rsrcMgr,
      uint64_t numBytes,
      ::GfxDriver::GL::BufferAccessType accessType =
          GfxDriver::GL::BufferAccessType::DEVICE_LOCAL,
      ::GfxDriver::GL::BufferAccessFreq accessFreq =
          GfxDriver::GL::BufferAccessFreq::DYNAMIC);

  ~QueryResultShaderStorageBuffer() override;
};

class QueryIndirectVbo : public QueryBuffer {
 public:
  explicit QueryIndirectVbo(
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryIndirectVbo(
      ::GfxDriver::GL::GLResourceManager& rsrcMgr,
      uint64_t numBytes,
      ::GfxDriver::GL::BufferAccessType accessType =
          ::GfxDriver::GL::BufferAccessType::DEVICE_LOCAL,
      ::GfxDriver::GL::BufferAccessFreq accessFreq =
          ::GfxDriver::GL::BufferAccessFreq::STATIC,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryIndirectVbo(
      ::GfxDriver::GL::GLResourceManager& rsrcMgr,
      const std::vector<::GfxDriver::GL::IndirectDrawVertexData>& items,
      ::GfxDriver::GL::BufferAccessType accessType =
          ::GfxDriver::GL::BufferAccessType::DEVICE_LOCAL,
      ::GfxDriver::GL::BufferAccessFreq accessFreq =
          ::GfxDriver::GL::BufferAccessFreq::STATIC,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  ~QueryIndirectVbo() override;

  ::GfxDriver::GL::GLIndirectDrawVertexBufferShPtr getGLIndirectVboPtr() const {
    CHECK(_bufRsrc);
    return std::dynamic_pointer_cast<::GfxDriver::GL::GLIndirectDrawVertexBuffer>(
        _bufRsrc);
  }

  uint32_t numItems() const {
    auto rsrc = getGLIndirectVboPtr();
    return (rsrc ? rsrc->numItems() : 0);
  }

 private:
  void _initBuffer(::GfxDriver::GL::GLResourceManager& rsrcMgr,
                   ::GfxDriver::GL::BufferAccessType accessType,
                   ::GfxDriver::GL::BufferAccessFreq accessFreq,
                   uint64_t numBytes);
};

class QueryResultIndirectVbo : public QueryIndirectVbo {
 public:
  using base_buffer_type = QueryIndirectVbo;
  explicit QueryResultIndirectVbo(::GfxDriver::GL::GLResourceManager& rsrcMgr,
                                  uint64_t numBytes,
                                  ::GfxDriver::GL::BufferAccessType accessType =
                                      ::GfxDriver::GL::BufferAccessType::DEVICE_LOCAL,
                                  ::GfxDriver::GL::BufferAccessFreq accessFreq =
                                      ::GfxDriver::GL::BufferAccessFreq::DYNAMIC);

  ~QueryResultIndirectVbo() override;
};

class QueryIndirectIbo : public QueryBuffer {
 public:
  explicit QueryIndirectIbo(
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryIndirectIbo(
      ::GfxDriver::GL::GLResourceManager& rsrcMgr,
      uint64_t numBytes,
      ::GfxDriver::GL::BufferAccessType accessType =
          ::GfxDriver::GL::BufferAccessType::DEVICE_LOCAL,
      ::GfxDriver::GL::BufferAccessFreq accessFreq =
          ::GfxDriver::GL::BufferAccessFreq::STATIC,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryIndirectIbo(
      ::GfxDriver::GL::GLResourceManager& rsrcMgr,
      const std::vector<::GfxDriver::GL::IndirectDrawIndexData>& items,
      ::GfxDriver::GL::BufferAccessType accessType =
          ::GfxDriver::GL::BufferAccessType::DEVICE_LOCAL,
      ::GfxDriver::GL::BufferAccessFreq accessFreq =
          ::GfxDriver::GL::BufferAccessFreq::STATIC,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  ~QueryIndirectIbo() override;

  ::GfxDriver::GL::GLIndirectDrawIndexBufferShPtr getGLIndirectIboPtr() const {
    CHECK(_bufRsrc);
    return std::dynamic_pointer_cast<::GfxDriver::GL::GLIndirectDrawIndexBuffer>(
        _bufRsrc);
  }

  uint32_t numItems() const {
    auto rsrc = getGLIndirectIboPtr();
    return (rsrc ? rsrc->numItems() : 0);
  }

 private:
  void _initBuffer(::GfxDriver::GL::GLResourceManager& rsrcMgr,
                   ::GfxDriver::GL::BufferAccessType accessType,
                   ::GfxDriver::GL::BufferAccessFreq accessFreq,
                   uint64_t numBytes);
};

class QueryResultIndirectIbo : public QueryIndirectIbo {
 public:
  using base_buffer_type = QueryIndirectIbo;
  explicit QueryResultIndirectIbo(::GfxDriver::GL::GLResourceManager& rsrcMgr,
                                  uint64_t numBytes,
                                  ::GfxDriver::GL::BufferAccessType accessType =
                                      ::GfxDriver::GL::BufferAccessType::DEVICE_LOCAL,
                                  ::GfxDriver::GL::BufferAccessFreq accessFreq =
                                      ::GfxDriver::GL::BufferAccessFreq::DYNAMIC);

  ~QueryResultIndirectIbo() override;
};

std::string to_string(const QueryBuffer::BufType value);

}  // namespace QueryRenderer

std::ostream& operator<<(std::ostream& os,
                         const QueryRenderer::QueryBuffer::BufType value);

#endif  // QUERYRENDERER_INTEROP_QUERYBUFFER_H_
