#ifndef QUERYRENDERER_INTEROP_TYPES_H_
#define QUERYRENDERER_INTEROP_TYPES_H_

#include <map>
#include <memory>
#include <vector>

namespace QueryRenderer {

class QueryBuffer;
using QueryBufferShPtr = std::shared_ptr<QueryBuffer>;
using QueryBufferWkPtr = std::weak_ptr<QueryBuffer>;

class BaseQueryLayoutBuffer;
using QueryLayoutBufferShPtr = std::shared_ptr<BaseQueryLayoutBuffer>;
using QueryLayoutBufferWkPtr = std::weak_ptr<BaseQueryLayoutBuffer>;

class QueryVertexBuffer;
using QueryVertexBufferShPtr = std::shared_ptr<QueryVertexBuffer>;
using QueryVertexBufferWkPtr = std::weak_ptr<QueryVertexBuffer>;

class QueryResultVertexBuffer;
using QueryResultVertexBufferUqPtr = std::unique_ptr<QueryResultVertexBuffer>;
using QueryResultVertexBufferShPtr = std::shared_ptr<QueryResultVertexBuffer>;

class QueryIndexBuffer;
using QueryIndexBufferShPtr = std::shared_ptr<QueryIndexBuffer>;
using QueryIndexBufferWkPtr = std::weak_ptr<QueryIndexBuffer>;

class QueryResultIndexBuffer;
using QueryResultIndexBufferShPtr = std::shared_ptr<QueryResultIndexBuffer>;
using QueryResultIndexBufferWkPtr = std::weak_ptr<QueryResultIndexBuffer>;

class QueryShaderStorageBuffer;
using QueryShaderStorageBufferShPtr = std::shared_ptr<QueryShaderStorageBuffer>;
using QueryShaderStorageBufferWkPtr = std::weak_ptr<QueryShaderStorageBuffer>;

class QueryResultShaderStorageBuffer;
using QueryResultShaderStorageBufferShPtr =
    std::shared_ptr<QueryResultShaderStorageBuffer>;
using QueryResultShaderStorageBufferWkPtr = std::weak_ptr<QueryResultShaderStorageBuffer>;

class QueryIndirectVbo;
using QueryIndirectVboShPtr = std::shared_ptr<QueryIndirectVbo>;
using QueryIndirectVboWkPtr = std::weak_ptr<QueryIndirectVbo>;

class QueryResultIndirectVbo;
using QueryResultIndirectVboShPtr = std::shared_ptr<QueryResultIndirectVbo>;
using QueryResultIndirectVboWkPtr = std::weak_ptr<QueryResultIndirectVbo>;

class QueryIndirectIbo;
using QueryIndirectIboShPtr = std::shared_ptr<QueryIndirectIbo>;
using QueryIndirectIboWkPtr = std::weak_ptr<QueryIndirectIbo>;

class QueryResultIndirectIbo;
using QueryResultIndirectIboShPtr = std::shared_ptr<QueryResultIndirectIbo>;
using QueryResultIndirectIboWkPtr = std::weak_ptr<QueryResultIndirectIbo>;

// extra data passed to poly cache
using RowsAndPolysPerRenderGroup = std::map<int, std::pair<int, int>>;
using RowsAndPolysPerRenderGroupUqPtr = std::unique_ptr<RowsAndPolysPerRenderGroup>;
using FirstVertPerRow = std::vector<size_t>;

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_INTEROP_TYPES_H_
