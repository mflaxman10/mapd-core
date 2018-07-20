#ifndef QUERYRENDERER_INTEROP_TYPES_H_
#define QUERYRENDERER_INTEROP_TYPES_H_

#include <memory>

namespace QueryRenderer {

class QueryBuffer;
typedef std::shared_ptr<QueryBuffer> QueryBufferShPtr;
typedef std::weak_ptr<QueryBuffer> QueryBufferWkPtr;

class BaseQueryLayoutBuffer;
typedef std::shared_ptr<BaseQueryLayoutBuffer> QueryLayoutBufferShPtr;
typedef std::weak_ptr<BaseQueryLayoutBuffer> QueryLayoutBufferWkPtr;

class QueryVertexBuffer;
typedef std::shared_ptr<QueryVertexBuffer> QueryVertexBufferShPtr;
typedef std::weak_ptr<QueryVertexBuffer> QueryVertexBufferWkPtr;

class QueryResultVertexBuffer;
typedef std::shared_ptr<QueryResultVertexBuffer> QueryResultVertexBufferShPtr;
typedef std::weak_ptr<QueryResultVertexBuffer> QueryResultVertexBufferWkPtr;

class QueryIndexBuffer;
typedef std::shared_ptr<QueryIndexBuffer> QueryIndexBufferShPtr;
typedef std::weak_ptr<QueryIndexBuffer> QueryIndexBufferWkPtr;

class QueryResultIndexBuffer;
typedef std::shared_ptr<QueryResultIndexBuffer> QueryResultIndexBufferShPtr;
typedef std::weak_ptr<QueryResultIndexBuffer> QueryResultIndexBufferWkPtr;

class QueryShaderStorageBuffer;
typedef std::shared_ptr<QueryShaderStorageBuffer> QueryShaderStorageBufferShPtr;
typedef std::weak_ptr<QueryShaderStorageBuffer> QueryShaderStorageBufferWkPtr;

class QueryResultShaderStorageBuffer;
typedef std::shared_ptr<QueryResultShaderStorageBuffer>
    QueryResultShaderStorageBufferShPtr;
typedef std::weak_ptr<QueryResultShaderStorageBuffer> QueryResultShaderStorageBufferWkPtr;

class QueryIndirectVbo;
typedef std::shared_ptr<QueryIndirectVbo> QueryIndirectVboShPtr;
typedef std::weak_ptr<QueryIndirectVbo> QueryIndirectVboWkPtr;

class QueryResultIndirectVbo;
typedef std::shared_ptr<QueryResultIndirectVbo> QueryResultIndirectVboShPtr;
typedef std::weak_ptr<QueryResultIndirectVbo> QueryResultIndirectVboWkPtr;

class QueryIndirectIbo;
typedef std::shared_ptr<QueryIndirectIbo> QueryIndirectIboShPtr;
typedef std::weak_ptr<QueryIndirectIbo> QueryIndirectIboWkPtr;

class QueryResultIndirectIbo;
typedef std::shared_ptr<QueryResultIndirectIbo> QueryResultIndirectIboShPtr;
typedef std::weak_ptr<QueryResultIndirectIbo> QueryResultIndirectIboWkPtr;

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_INTEROP_TYPES_H_
