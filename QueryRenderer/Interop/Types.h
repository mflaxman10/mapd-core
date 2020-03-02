#ifndef QUERYRENDERER_INTEROP_TYPES_H_
#define QUERYRENDERER_INTEROP_TYPES_H_

#include <map>
#include <memory>
#include <vector>

namespace QueryRenderer {

class QueryBuffer;
using QueryBufferShPtr = std::shared_ptr<QueryBuffer>;
using QueryBufferWkPtr = std::weak_ptr<QueryBuffer>;

class QueryLayoutBuffer;
using QueryLayoutBufferShPtr = std::shared_ptr<QueryLayoutBuffer>;

class QueryVertexBuffer;
using QueryVertexBufferShPtr = std::shared_ptr<QueryVertexBuffer>;
using QueryVertexBufferWkPtr = std::weak_ptr<QueryVertexBuffer>;

class QueryIndexBuffer;
using QueryIndexBufferShPtr = std::shared_ptr<QueryIndexBuffer>;
using QueryIndexBufferWkPtr = std::weak_ptr<QueryIndexBuffer>;

class QueryShaderStorageBuffer;
using QueryShaderStorageBufferShPtr = std::shared_ptr<QueryShaderStorageBuffer>;
using QueryShaderStorageBufferWkPtr = std::weak_ptr<QueryShaderStorageBuffer>;

class QueryIndirectVbo;
using QueryIndirectVboShPtr = std::shared_ptr<QueryIndirectVbo>;
using QueryIndirectVboWkPtr = std::weak_ptr<QueryIndirectVbo>;

class QueryIndirectIbo;
using QueryIndirectIboShPtr = std::shared_ptr<QueryIndirectIbo>;
using QueryIndirectIboWkPtr = std::weak_ptr<QueryIndirectIbo>;

// extra data passed to poly cache
using RowsAndPolysPerRenderGroup = std::map<int, std::pair<int, int>>;
using RowsAndPolysPerRenderGroupUqPtr = std::unique_ptr<RowsAndPolysPerRenderGroup>;
using FirstVertPerRow = std::vector<size_t>;

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_INTEROP_TYPES_H_
