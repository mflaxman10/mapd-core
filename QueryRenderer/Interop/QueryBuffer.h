#ifndef QUERYRENDERER_INTEROP_QUERYBUFFER_H_
#define QUERYRENDERER_INTEROP_QUERYBUFFER_H_

#include <Rendering/Renderer/GL/Resources/GLIndexBuffer.h>
#include <Rendering/Renderer/GL/Resources/GLIndirectDrawBuffer.h>
#include <Rendering/Renderer/GL/Resources/GLShaderStorageBuffer.h>
#include <Rendering/Renderer/GL/Resources/GLVertexBuffer.h>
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
  unsigned int numBytes;
  bool mapped;

  CudaHandle() : handle(nullptr), numBytes(0), mapped(false) {}
  CudaHandle(void* handle, const unsigned int numBytes, const bool mapped)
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

// extra data passed to poly cache
using RowsAndPolysPerRenderGroup = std::map<int, std::pair<int, int>>;
using FirstVertPerRow = std::vector<size_t>;

class QueryBuffer {
 public:
  enum class BufType { QUERY_BUFFER = 0, QUERY_RESULT_BUFFER };

  explicit QueryBuffer(BufType type = BufType::QUERY_BUFFER);

  virtual ~QueryBuffer();

  virtual size_t getNumUsedBytes(const QueryDataLayoutShPtr& layoutPtr = nullptr) const {
    RUNTIME_EX_ASSERT(!layoutPtr,
                      "getNumUsedBytes() must take no arguments. Perhaps this function "
                      "was meant to be overridden by a "
                      "derived class");
    return _usedBytes;
  }
  size_t getNumBytes() const { return (_bufRsrc ? _bufRsrc->getNumBytes() : 0); }
  virtual void reset() { _usedBytes = 0; }

  BufType getType() const { return _type; }
  ::Rendering::GL::Resources::GLResourceType getGLResourceType() const {
    CHECK(_bufRsrc);
    return _bufRsrc->getResourceType();
  }

  ::Rendering::GL::Resources::GLBaseBufferShPtr getGLBufferPtr() const {
    CHECK(_bufRsrc);
    return _bufRsrc;
  }

  virtual ::Rendering::GL::Resources::GLBufferAttrType getAttributeType(
      const std::string& attrName,
      const QueryDataLayoutShPtr& layoutPtr = nullptr) const {
    THROW_RUNTIME_EX("QueryBuffer::getAttributeType() is undefined for " +
                     std::to_string(static_cast<int>(getType())));
  }

  virtual ::Rendering::GL::TypeGLShPtr getAttributeTypeGL(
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

  void updatePostQuery(size_t numUsedBytes);

  virtual void resize(size_t numBytes);
  virtual void rebuild(size_t numBytes);

  virtual operator std::string() const;

 protected:
  Rendering::GL::Resources::GLBaseBufferShPtr _bufRsrc;

  size_t _getGpuId() const;
  void _setUsedBytes(size_t usedBytes) { _usedBytes = usedBytes; }
  std::string _printInfo() const;

#ifdef HAVE_CUDA
  void _initCudaGraphicsResource();
  void _removeCudaGraphicsResource();
#endif

 private:
  BufType _type;
  bool _isActive;
  size_t _usedBytes;

#ifdef HAVE_CUDA
  CUdeviceptr _activeDevPtr;
  size_t _activeUsedBytes;

  std::unordered_map<CUcontext, CUgraphicsResource> _cudaResourceMap;
  std::unordered_set<CUgraphicsResource> _mappedCudaResources;

  CUgraphicsResource _getCudaGraphicsResource();

  void _mapCudaGraphicsResource(CUgraphicsResource& rsrc);
  void _unmapCudaGraphicsResource(CUgraphicsResource& rsrc);
#endif  // HAVE_CUDA
};

class BaseQueryLayoutBuffer : public QueryBuffer {
 public:
  virtual ~BaseQueryLayoutBuffer() {}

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
          typename GLLayoutType = ::Rendering::GL::Resources::GLBaseBufferLayout>
class QueryLayoutBuffer : public BaseQueryLayoutBuffer {
 public:
  explicit QueryLayoutBuffer(
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER)
      : BaseQueryLayoutBuffer(type) {}

  virtual ~QueryLayoutBuffer() {}

  size_t getNumUsedBytes(const QueryDataLayoutShPtr& layoutPtr = nullptr) const final {
    CHECK(_bufRsrc && (!layoutPtr || layoutPtr->hasBeenConverted()));
    return _getGLResource()->getNumUsedBytes(layoutPtr ? layoutPtr->getBufferLayout()
                                                       : nullptr);
  }
  size_t getLayoutOffsetBytes(const QueryDataLayoutShPtr& layoutPtr = nullptr) const {
    CHECK(_bufRsrc && layoutPtr && layoutPtr->hasBeenConverted());
    return _getGLResource()->getBufferLayoutData(layoutPtr->getBufferLayout()).second;
  }

  void reset() final {
    QueryBuffer::reset();
    deleteAllQueryDataLayouts();
  }

  bool hasAttribute(const std::string& attrName,
                    const QueryDataLayoutShPtr& layoutPtr = nullptr) const {
    CHECK(_bufRsrc && (!layoutPtr || layoutPtr->hasBeenConverted()));
    return _getGLResource()->hasAttribute(
        attrName, (layoutPtr ? layoutPtr->getBufferLayout() : nullptr));
  }

  bool hasBufferLayout(const QueryDataLayoutShPtr& layoutPtr) const {
    CHECK(!layoutPtr || layoutPtr->hasBeenConverted());
    return _getGLResource()->hasBufferLayout(
        (layoutPtr ? layoutPtr->getBufferLayout() : nullptr));
  }

  ::Rendering::GL::Resources::GLBufferAttrType getAttributeType(
      const std::string& attrName,
      const QueryDataLayoutShPtr& layoutPtr = nullptr) const final {
    CHECK(_bufRsrc && (!layoutPtr || layoutPtr->hasBeenConverted()));
    return _getGLResource()->getAttributeType(
        attrName, (layoutPtr ? layoutPtr->getBufferLayout() : nullptr));
  }

  ::Rendering::GL::TypeGLShPtr getAttributeTypeGL(
      const std::string& attrName,
      const QueryDataLayoutShPtr& layoutPtr = nullptr) const final {
    CHECK(_bufRsrc && (!layoutPtr || layoutPtr->hasBeenConverted()));
    return _getGLResource()->getAttributeTypeGL(
        attrName, (layoutPtr ? layoutPtr->getBufferLayout() : nullptr));
  }

  void setBufferLayout(const std::shared_ptr<GLLayoutType>& bufferLayout,
                       size_t usedBytes,
                       size_t offsetBytes) {
    size_t bytesPerVertex = bufferLayout->getNumBytesPerItem();
    RUNTIME_EX_ASSERT(
        usedBytes % bytesPerVertex == 0,
        "QueryLayoutBuffer " + std::to_string(_getGpuId()) +
            ": Buffer layout bytes-per-vertex " + std::to_string(bytesPerVertex) +
            " does not align with the number of used bytes in the buffer: " +
            std::to_string(usedBytes) + ".");

    CHECK(_bufRsrc);
    _getGLResource()->replaceBufferLayoutAtOffset(bufferLayout, usedBytes, offsetBytes);
  }

  void bufferData(void* data,
                  const size_t numBytes,
                  const std::shared_ptr<GLLayoutType>& layoutPtr) {
    CHECK(_bufRsrc);
    _getGLResource()->bufferData(data, numBytes, layoutPtr);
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
void QueryLayoutBuffer<::Rendering::GL::Resources::GLShaderStorageBuffer,
                       ::Rendering::GL::Resources::GLShaderBlockLayout>::
    setQueryDataLayout(const bool useInt64,
                       const QueryDataLayoutShPtr& queryDataLayoutPtr,
                       size_t usedBytes,
                       size_t offsetBytes);

class QueryVertexBuffer
    : public QueryLayoutBuffer<::Rendering::GL::Resources::GLVertexBuffer> {
 public:
  explicit QueryVertexBuffer(
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryVertexBuffer(
      ::Rendering::GL::GLResourceManager* rsrcMgr,
      ::Rendering::GL::Resources::BufferAccessType accessType =
          ::Rendering::GL::Resources::BufferAccessType::READ_AND_WRITE,
      ::Rendering::GL::Resources::BufferAccessFreq accessFreq =
          ::Rendering::GL::Resources::BufferAccessFreq::STATIC,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryVertexBuffer(
      ::Rendering::GL::GLResourceManager* rsrcMgr,
      size_t numBytes,
      ::Rendering::GL::Resources::BufferAccessType accessType =
          ::Rendering::GL::Resources::BufferAccessType::READ_AND_WRITE,
      ::Rendering::GL::Resources::BufferAccessFreq accessFreq =
          ::Rendering::GL::Resources::BufferAccessFreq::STATIC,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  ~QueryVertexBuffer();

  ::Rendering::GL::Resources::GLVertexBufferShPtr getGLVertexBufferPtr() const {
    return _getGLResource();
  }

  int numVertices(const QueryDataLayoutShPtr& layoutPtr = nullptr) const {
    auto rsrc = getGLVertexBufferPtr();
    CHECK(!layoutPtr || layoutPtr->hasBeenConverted());
    return (rsrc ? rsrc->numVertices(layoutPtr ? layoutPtr->getBufferLayout() : nullptr)
                 : 0);
  }

 private:
  void _initBuffer(::Rendering::GL::GLResourceManager* rsrcMgr,
                   ::Rendering::GL::Resources::BufferAccessType accessType,
                   ::Rendering::GL::Resources::BufferAccessFreq accessFreq,
                   size_t numBytes = 0);
};

class QueryResultVertexBuffer : public QueryVertexBuffer {
 public:
  using base_buffer_type = QueryVertexBuffer;
  explicit QueryResultVertexBuffer(
      ::Rendering::GL::GLResourceManager* rsrcMgr,
      size_t numBytes,
      ::Rendering::GL::Resources::BufferAccessType accessType =
          ::Rendering::GL::Resources::BufferAccessType::COPY,
      ::Rendering::GL::Resources::BufferAccessFreq accessFreq =
          ::Rendering::GL::Resources::BufferAccessFreq::DYNAMIC);

  ~QueryResultVertexBuffer();
};

class QueryIndexBuffer : public QueryBuffer {
 public:
  explicit QueryIndexBuffer(
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryIndexBuffer(
      Rendering::GL::GLResourceManager* rsrcMgr,
      size_t numBytes,
      ::Rendering::GL::Resources::GLIndexBuffer::IndexType indexType =
          ::Rendering::GL::Resources::GLIndexBuffer::IndexType::UNSIGNED_INT,
      ::Rendering::GL::Resources::BufferAccessType accessType =
          ::Rendering::GL::Resources::BufferAccessType::READ_AND_WRITE,
      ::Rendering::GL::Resources::BufferAccessFreq accessFreq =
          ::Rendering::GL::Resources::BufferAccessFreq::STATIC,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryIndexBuffer(
      ::Rendering::GL::GLResourceManager* rsrcMgr,
      const std::vector<unsigned char>& items,
      ::Rendering::GL::Resources::BufferAccessType accessType =
          ::Rendering::GL::Resources::BufferAccessType::READ_AND_WRITE,
      ::Rendering::GL::Resources::BufferAccessFreq accessFreq =
          ::Rendering::GL::Resources::BufferAccessFreq::STATIC,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryIndexBuffer(
      ::Rendering::GL::GLResourceManager* rsrcMgr,
      const std::vector<unsigned short>& items,
      ::Rendering::GL::Resources::BufferAccessType accessType =
          ::Rendering::GL::Resources::BufferAccessType::READ_AND_WRITE,
      ::Rendering::GL::Resources::BufferAccessFreq accessFreq =
          ::Rendering::GL::Resources::BufferAccessFreq::STATIC,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryIndexBuffer(
      ::Rendering::GL::GLResourceManager* rsrcMgr,
      const std::vector<unsigned int>& items,
      ::Rendering::GL::Resources::BufferAccessType accessType =
          ::Rendering::GL::Resources::BufferAccessType::READ_AND_WRITE,
      ::Rendering::GL::Resources::BufferAccessFreq accessFreq =
          ::Rendering::GL::Resources::BufferAccessFreq::STATIC,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  ~QueryIndexBuffer();

  ::Rendering::GL::Resources::GLIndexBufferShPtr getGLIndexBufferPtr() const {
    CHECK(_bufRsrc);
    return std::dynamic_pointer_cast<::Rendering::GL::Resources::GLIndexBuffer>(_bufRsrc);
  }

  size_t numItems() const {
    auto rsrc = getGLIndexBufferPtr();
    return (rsrc ? rsrc->numItems() : 0);
  }

 private:
  void _initBuffer(::Rendering::GL::GLResourceManager* rsrcMgr,
                   ::Rendering::GL::Resources::GLIndexBuffer::IndexType indexType,
                   ::Rendering::GL::Resources::BufferAccessType accessType,
                   ::Rendering::GL::Resources::BufferAccessFreq accessFreq,
                   size_t numBytes);
};

class QueryResultIndexBuffer : public QueryIndexBuffer {
 public:
  using base_buffer_type = QueryIndexBuffer;
  explicit QueryResultIndexBuffer(
      ::Rendering::GL::GLResourceManager* rsrcMgr,
      size_t numBytes,
      ::Rendering::GL::Resources::GLIndexBuffer::IndexType indexType =
          ::Rendering::GL::Resources::GLIndexBuffer::IndexType::UNSIGNED_INT,
      ::Rendering::GL::Resources::BufferAccessType accessType =
          ::Rendering::GL::Resources::BufferAccessType::COPY,
      ::Rendering::GL::Resources::BufferAccessFreq accessFreq =
          ::Rendering::GL::Resources::BufferAccessFreq::DYNAMIC);

  ~QueryResultIndexBuffer();
};

class QueryShaderStorageBuffer
    : public QueryLayoutBuffer<::Rendering::GL::Resources::GLShaderStorageBuffer,
                               ::Rendering::GL::Resources::GLShaderBlockLayout> {
 public:
  explicit QueryShaderStorageBuffer(
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryShaderStorageBuffer(
      ::Rendering::GL::GLResourceManager* rsrcMgr,
      ::Rendering::GL::Resources::BufferAccessType accessType =
          ::Rendering::GL::Resources::BufferAccessType::READ_AND_WRITE,
      ::Rendering::GL::Resources::BufferAccessFreq accessFreq =
          ::Rendering::GL::Resources::BufferAccessFreq::STATIC,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryShaderStorageBuffer(
      ::Rendering::GL::GLResourceManager* rsrcMgr,
      size_t numBytes,
      ::Rendering::GL::Resources::BufferAccessType accessType =
          ::Rendering::GL::Resources::BufferAccessType::READ_AND_WRITE,
      ::Rendering::GL::Resources::BufferAccessFreq accessFreq =
          ::Rendering::GL::Resources::BufferAccessFreq::STATIC,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  ~QueryShaderStorageBuffer();

  ::Rendering::GL::Resources::GLShaderStorageBufferShPtr getGLShaderStorageBufferPtr()
      const {
    CHECK(_bufRsrc);
    return std::dynamic_pointer_cast<::Rendering::GL::Resources::GLShaderStorageBuffer>(
        _bufRsrc);
  }

 private:
  void _initBuffer(::Rendering::GL::GLResourceManager* rsrcMgr,
                   ::Rendering::GL::Resources::BufferAccessType accessType,
                   ::Rendering::GL::Resources::BufferAccessFreq accessFreq,
                   size_t numBytes = 0);
};

class QueryResultShaderStorageBuffer : public QueryShaderStorageBuffer {
 public:
  using base_buffer_type = QueryShaderStorageBuffer;
  explicit QueryResultShaderStorageBuffer(
      ::Rendering::GL::GLResourceManager* rsrcMgr,
      size_t numBytes,
      ::Rendering::GL::Resources::BufferAccessType accessType =
          Rendering::GL::Resources::BufferAccessType::COPY,
      ::Rendering::GL::Resources::BufferAccessFreq accessFreq =
          Rendering::GL::Resources::BufferAccessFreq::DYNAMIC);

  ~QueryResultShaderStorageBuffer();
};

class QueryIndirectVbo : public QueryBuffer {
 public:
  explicit QueryIndirectVbo(
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryIndirectVbo(
      ::Rendering::GL::GLResourceManager* rsrcMgr,
      size_t numBytes,
      ::Rendering::GL::Resources::BufferAccessType accessType =
          ::Rendering::GL::Resources::BufferAccessType::READ_AND_WRITE,
      ::Rendering::GL::Resources::BufferAccessFreq accessFreq =
          ::Rendering::GL::Resources::BufferAccessFreq::STATIC,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryIndirectVbo(
      ::Rendering::GL::GLResourceManager* rsrcMgr,
      const std::vector<::Rendering::GL::Resources::IndirectDrawVertexData>& items,
      ::Rendering::GL::Resources::BufferAccessType accessType =
          ::Rendering::GL::Resources::BufferAccessType::READ_AND_WRITE,
      ::Rendering::GL::Resources::BufferAccessFreq accessFreq =
          ::Rendering::GL::Resources::BufferAccessFreq::STATIC,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  ~QueryIndirectVbo();

  ::Rendering::GL::Resources::GLIndirectDrawVertexBufferShPtr getGLIndirectVboPtr()
      const {
    CHECK(_bufRsrc);
    return std::dynamic_pointer_cast<
        ::Rendering::GL::Resources::GLIndirectDrawVertexBuffer>(_bufRsrc);
  }

  size_t numItems() const {
    auto rsrc = getGLIndirectVboPtr();
    return (rsrc ? rsrc->numItems() : 0);
  }

 private:
  void _initBuffer(::Rendering::GL::GLResourceManager* rsrcMgr,
                   ::Rendering::GL::Resources::BufferAccessType accessType,
                   ::Rendering::GL::Resources::BufferAccessFreq accessFreq,
                   size_t numBytes);
};

class QueryResultIndirectVbo : public QueryIndirectVbo {
 public:
  using base_buffer_type = QueryIndirectVbo;
  explicit QueryResultIndirectVbo(
      ::Rendering::GL::GLResourceManager* rsrcMgr,
      size_t numBytes,
      ::Rendering::GL::Resources::BufferAccessType accessType =
          ::Rendering::GL::Resources::BufferAccessType::COPY,
      ::Rendering::GL::Resources::BufferAccessFreq accessFreq =
          ::Rendering::GL::Resources::BufferAccessFreq::DYNAMIC);

  ~QueryResultIndirectVbo();
};

class QueryIndirectIbo : public QueryBuffer {
 public:
  explicit QueryIndirectIbo(
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryIndirectIbo(
      ::Rendering::GL::GLResourceManager* rsrcMgr,
      size_t numBytes,
      ::Rendering::GL::Resources::BufferAccessType accessType =
          ::Rendering::GL::Resources::BufferAccessType::READ_AND_WRITE,
      ::Rendering::GL::Resources::BufferAccessFreq accessFreq =
          ::Rendering::GL::Resources::BufferAccessFreq::STATIC,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  explicit QueryIndirectIbo(
      ::Rendering::GL::GLResourceManager* rsrcMgr,
      const std::vector<::Rendering::GL::Resources::IndirectDrawIndexData>& items,
      ::Rendering::GL::Resources::BufferAccessType accessType =
          ::Rendering::GL::Resources::BufferAccessType::READ_AND_WRITE,
      ::Rendering::GL::Resources::BufferAccessFreq accessFreq =
          ::Rendering::GL::Resources::BufferAccessFreq::STATIC,
      QueryBuffer::BufType type = QueryBuffer::BufType::QUERY_BUFFER);

  ~QueryIndirectIbo();

  ::Rendering::GL::Resources::GLIndirectDrawIndexBufferShPtr getGLIndirectIboPtr() const {
    CHECK(_bufRsrc);
    return std::dynamic_pointer_cast<
        ::Rendering::GL::Resources::GLIndirectDrawIndexBuffer>(_bufRsrc);
  }

  size_t numItems() const {
    auto rsrc = getGLIndirectIboPtr();
    return (rsrc ? rsrc->numItems() : 0);
  }

 private:
  void _initBuffer(::Rendering::GL::GLResourceManager* rsrcMgr,
                   ::Rendering::GL::Resources::BufferAccessType accessType,
                   ::Rendering::GL::Resources::BufferAccessFreq accessFreq,
                   size_t numBytes);
};

class QueryResultIndirectIbo : public QueryIndirectIbo {
 public:
  using base_buffer_type = QueryIndirectIbo;
  explicit QueryResultIndirectIbo(
      ::Rendering::GL::GLResourceManager* rsrcMgr,
      size_t numBytes,
      ::Rendering::GL::Resources::BufferAccessType accessType =
          ::Rendering::GL::Resources::BufferAccessType::COPY,
      ::Rendering::GL::Resources::BufferAccessFreq accessFreq =
          ::Rendering::GL::Resources::BufferAccessFreq::DYNAMIC);

  ~QueryResultIndirectIbo();
};

std::string to_string(const QueryBuffer::BufType value);

}  // namespace QueryRenderer

std::ostream& operator<<(std::ostream& os,
                         const QueryRenderer::QueryBuffer::BufType value);

#endif  // QUERYRENDERER_INTEROP_QUERYBUFFER_H_
