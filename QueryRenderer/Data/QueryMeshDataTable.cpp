#include "QueryRenderer/Data/QueryMeshDataTable.h"

#include "GfxDriver/RenderLogger.h"
#include "QueryRenderer/Data/Utils.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Utils/StringUtils.h"
#include "Shared/StringTransform.h"

namespace QueryRenderer {

std::string SqlQueryMeshDataTableJSON::to_string(const MeshFormatType mesh_format_type) {
  switch (mesh_format_type) {
    case MeshFormatType::kRasterMesh2d:
      return "raster_mesh2d";
    case MeshFormatType::kUnknown:
      return "unknown";
  }
  UNREACHABLE();
  return "";
}

BaseQueryMeshDataTable::PerGpuData::PerGpuData(RootPerGpuData& root_data,
                                               QueryVertexBufferShPtr in_vbo,
                                               QueryIndexBufferShPtr in_ibo)
    : BasePerGpuData(root_data), vbo(std::move(in_vbo)), ibo(std::move(in_ibo)) {}

BaseQueryMeshDataTable::PerGpuData::~PerGpuData() {
  clear();
}

void BaseQueryMeshDataTable::PerGpuData::clear() {
  RENDER_LOG_SCOPE_P(getGpuId());
  auto& root_per_gpu_data = getRootPerGpuData();
  QueryVertexBufferWkPtr vbo_wk = vbo;
  vbo = nullptr;
  RENDER_LOG() << "setting vbo inactive - use count: " << vbo_wk.use_count();
  root_per_gpu_data.getVboBufferPool().setRsrcInactive(vbo_wk);

  QueryIndexBufferWkPtr ibo_wk = ibo;
  ibo = nullptr;
  RENDER_LOG() << "setting ibo inactive - use count: " << ibo_wk.use_count();
  root_per_gpu_data.getIboBufferPool().setRsrcInactive(ibo_wk);
}

std::vector<GpuId> BaseQueryMeshDataTable::getUsedGpuIds() const {
  std::vector<GpuId> rtn;
  for (auto& itr : per_gpu_data_) {
    rtn.push_back(itr.first);
  }
  return rtn;
}

BaseQueryMeshDataTable::PerGpuData& BaseQueryMeshDataTable::getPerGpuData(
    const GpuId gpu_id) {
  return const_cast<PerGpuData&>(
      static_cast<const BaseQueryMeshDataTable&>(*this).getPerGpuData(gpu_id));
}

const BaseQueryMeshDataTable::PerGpuData& BaseQueryMeshDataTable::getPerGpuData(
    const GpuId gpu_id) const {
  auto itr = per_gpu_data_.find(gpu_id);
  RUNTIME_EX_ASSERT(
      itr != per_gpu_data_.end(),
      "Cannot find gpu id: " + std::to_string(gpu_id) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));
  return itr->second;
}

const gfx::IndexBuffer* BaseQueryMeshDataTable::getIndexBuffer(const GpuId gpu_id) const {
  auto const& gpu_data = getPerGpuData(gpu_id);
  return (gpu_data.ibo ? gpu_data.ibo->unmapForDraw() : nullptr);
}

void BaseQueryMeshDataTable::initGpuResourcesFromBuffers(
    const GlobalRenderContext& global_ctx,
    const std::string& vega_data_table_name) {
  RENDER_LOG_SCOPE() << "table name: " << vega_data_table_name;

  std::vector<GpuId> unused_gpus;
  switch (getInputFormat()) {
    case DataInputFormat::kSQL: {
      RUNTIME_EX_ASSERT(vega_data_table_name.size() > 0,
                        "Unable to find name for poly data table when attempting to "
                        "initialize from buffers.");
      for (const auto& item : global_ctx.getRootPerGpuData()) {
        auto tmp_data_ptrs =
            item->getTmpRasterMeshBuffersForDataTable(vega_data_table_name);
        if (tmp_data_ptrs) {
          RENDER_LOG() << "adding: " << item->getGpuId();
          auto [itr, was_inserted] = per_gpu_data_.try_emplace(item->getGpuId(), *item);

          if (!was_inserted) {
            RENDER_LOG() << "clearing: " << item->getGpuId();
            itr->second.clear();
          }

          CHECK(itr->second.vbo == nullptr);
          CHECK(itr->second.ibo == nullptr);

          itr->second.vbo = tmp_data_ptrs->vbo.lock();
          itr->second.ibo = tmp_data_ptrs->ibo.lock();
        } else {
          unused_gpus.push_back(item->getGpuId());
        }
      }
      break;
    }
    default:
      THROW_RUNTIME_EX("Unsupported data table type for multi-gpu configuration: " +
                       std::to_string(static_cast<int>(getInputFormat())));
  }

  for (auto gpu_id : unused_gpus) {
    RENDER_LOG() << "erasing: " << gpu_id;
    per_gpu_data_.erase(gpu_id);
  }
}

SqlQueryMeshDataTableJSON::SqlQueryMeshDataTableJSON(QueryRendererContext& ctx,
                                                     const std::string& name,
                                                     const JSONLocation& json_loc)
    : BaseQueryMeshDataTable()
    , BaseQueryDataTableSQLJSON(ctx, name, json_loc, RenderQuerySpecialtyType::kMesh2d)
    , mesh_format_type_{MeshFormatType::kUnknown} {
  updateFromJSONObjInternal(json_loc);
}

bool SqlQueryMeshDataTableJSON::hasData() const {
  auto vbo_layout = getVboQueryDataLayout();
  if (vbo_layout) {
    for (auto& item : per_gpu_data_) {
      if (item.second.vbo && item.second.vbo->numVertices(vbo_layout) > 0 &&
          item.second.ibo && item.second.ibo->numItems() > 0) {
        return true;
      }
    }
  }
  return false;
}

bool SqlQueryMeshDataTableJSON::hasAttribute(const std::string& attr_name) const {
  const auto layout = getVboQueryDataLayout();
  return (layout ? layout->hasAttribute(attr_name) : false);
}

std::set<std::string> SqlQueryMeshDataTableJSON::getAllAttrNames() const {
  const auto layout = getVboQueryDataLayout();
  if (layout) {
    const auto attrs = layout->getAllAttrNames();
    return std::set<std::string>(attrs.begin(), attrs.end());
  }
  return {};
}

QueryLayoutBufferWkPtr SqlQueryMeshDataTableJSON::getAttributeDataBuffer(
    const GpuId gpu_id,
    const std::string& attr_name) {
  auto itr = per_gpu_data_.find(gpu_id);

  RUNTIME_EX_ASSERT(
      itr != per_gpu_data_.end(),
      createJSONRefError("Cannot find mesh2d data for gpu " + std::to_string(gpu_id) +
                         ". Used gpus: " + QueryRenderer::to_string(getUsedGpuIds())));

  RUNTIME_EX_ASSERT(
      itr->second.vbo,
      createJSONRefError("Cannot get the mesh2d data buffer for " + attr_name +
                         " in table " + getPrimaryTableName() +
                         ". The table's data has not been initialized yet."));

  auto layout = getVboQueryDataLayout();
  CHECK(layout);
  RUNTIME_EX_ASSERT(itr->second.vbo->hasAttribute(attr_name, layout.get()),
                    createJSONRefError("Attribute \"" + attr_name +
                                       "\" does not exist in the mesh2d data buffer."));

  return itr->second.vbo;
}

std::map<GpuId, QueryLayoutBufferWkPtr>
SqlQueryMeshDataTableJSON::getAttributeDataBuffers(const std::string& attr_name) {
  std::map<GpuId, QueryLayoutBufferWkPtr> rtn;

  if (hasData()) {
    const auto vbo_layout = getVboQueryDataLayout();
    for (auto& itr : per_gpu_data_) {
      if (itr.second.vbo && itr.second.vbo->hasAttribute(attr_name, vbo_layout.get())) {
        rtn.insert({itr.first, itr.second.vbo});
      } else {
        RUNTIME_EX_ASSERT(
            !itr.second.vbo,
            createJSONRefError("Cannot get data buffer for \"" + attr_name +
                               "\". The attribute does not exist in the mesh2d data."));
        // if we reach here, the data is empty, or in other words possible empty query
      }
    }
  }

  return rtn;
}

SQLTypeInfo SqlQueryMeshDataTableJSON::getAttributeTypeInfo(
    const std::string& attr_name) const {
  auto layout = getVboQueryDataLayout();
  RUNTIME_EX_ASSERT(
      layout,
      createJSONRefError("Cannot get the layout for attribute \"" + attr_name +
                         "\". The mesh2d data table has no data."));
  return layout->getAttrSQLTypeInfoRef(attr_name);
}

QueryDataType SqlQueryMeshDataTableJSON::getAttributeType(
    const std::string& attr_name) const {
  return convertToQueryDataType(getAttributeBufferType(attr_name));
}

gfx::BufferAttrType SqlQueryMeshDataTableJSON::getAttributeBufferType(
    const std::string& attr_name) const {
  const auto layout = getVboQueryDataLayout();
  RUNTIME_EX_ASSERT(
      layout,
      createJSONRefError("Cannot get attribute type for attribute \"" + attr_name +
                         "\" in mesh2d data table \"" + getName() +
                         "\". The table has not been initialized with data."));

  return layout->getBufferLayout()->getAttributeType(attr_name);
}

gfx::BufferLayoutShPtr SqlQueryMeshDataTableJSON::getAttributeBufferLayout(
    const std::string& attr_name) {
  auto layout = getVboQueryDataLayout();
  RUNTIME_EX_ASSERT(
      layout,
      createJSONRefError("Cannot get the layout for attribute \"" + attr_name +
                         "\". The mesh2d data table '" + getName() + "' has no data."));

  RUNTIME_EX_ASSERT(
      layout->hasAttribute(attr_name),
      createJSONRefError("Cannot find a layout for the attribute \"" + attr_name +
                         "\" in the mesh2d data table '" + getName() + "'."));
  return layout->getBufferLayout();
}

int SqlQueryMeshDataTableJSON::numRows(const GpuId gpu_id) {
  auto itr = per_gpu_data_.find(gpu_id);

  RUNTIME_EX_ASSERT(
      itr != per_gpu_data_.end(),
      createJSONRefError("Cannot find number of rows for mesh2d data format on gpu " +
                         std::to_string(gpu_id)));

  return itr->second.vbo->numVertices(getVboQueryDataLayout());
}

void SqlQueryMeshDataTableJSON::updateFromJSONObjInternal(const JSONLocation& json_loc,
                                                          const bool force_update) {
  RENDER_LOG_SCOPE();
  BaseQueryDataTableSQLJSON::updateFromJSONObjInternal(json_loc, force_update);

  const auto format_loc = json_loc.getMember(JSONSchema_v1::Data::kFormatProp);
  CHECK(format_loc.isValid());
  CHECK(format_loc.isObject());

  auto format_type_loc = format_loc.getMember(JSONSchema_v1::Data::kTypeProp);
  CHECK(format_type_loc.isValid());
  CHECK(format_type_loc.isString());

  auto const format_type = to_lower(format_type_loc.getString());

  if (format_type == "raster_mesh2d") {
    mesh_format_type_ = MeshFormatType::kRasterMesh2d;
  } else {
    // NOTE: format_type should've already been validated
    CHECK(false);
  }

  const auto coords_loc = format_loc.getMember(JSONSchema_v1::Data::kCoordsProp);
  RUNTIME_EX_ASSERT(
      coords_loc.isValid() && coords_loc.isObject(),
      RapidJSONUtils::createJsonParseError(
          coords_loc,
          "The '" + std::string(JSONSchema_v1::Data::kCoordsProp) +
              "' property of mesh data object '" + name_ + "' with mesh type " +
              to_string(mesh_format_type_) + " must exist and be an object."));

  const auto x_loc = coords_loc.getMember(JSONSchema_v1::Data::kXProp);
  RUNTIME_EX_ASSERT(
      x_loc.isValid() && x_loc.isString(),
      RapidJSONUtils::createJsonParseError(
          x_loc.isValid() ? x_loc : coords_loc,
          "Mesh data object '" + name_ + "' with mesh type " +
              to_string(mesh_format_type_) +
              " must contain a coords object consisting of a string property '" +
              std::string(JSONSchema_v1::Data::kXProp) + "'"));

  const auto y_loc = coords_loc.getMember(JSONSchema_v1::Data::kYProp);
  RUNTIME_EX_ASSERT(
      y_loc.isValid() && y_loc.isString(),
      RapidJSONUtils::createJsonParseError(
          y_loc.isValid() ? y_loc : coords_loc,
          "Mesh data object '" + name_ + "' with mesh type " +
              to_string(mesh_format_type_) +
              " must contain a coords object consisting of a string property '" +
              std::string(JSONSchema_v1::Data::kYProp) + "'"));

  RENDER_LOG() << "** running query **";
  runQueryAndInitResources(ctx_.getGlobalContext(), true, json_loc);
}

bool SqlQueryMeshDataTableJSON::runQueryAndInitResources(
    const GlobalRenderContext& global_ctx,
    const bool is_initializing,
    const JSONLocation& json_loc) {
  RENDER_LOG_SCOPE();

  // first run the sql query, then initialize resources
  auto const query_execd =
      executeQuery(&json_loc, boost::none, heavyai::InSituFlags::kForcedNonInSitu);

  BaseQueryMeshDataTable::initGpuResourcesFromBuffers(global_ctx, name_);

  return query_execd;
}

bool SqlQueryMeshDataTableJSON::initGpuResources(const GlobalRenderContext& global_ctx) {
  // no-op, data should have been generated in updateFromJSONObjInternal
  return false;
}

}  // namespace QueryRenderer
