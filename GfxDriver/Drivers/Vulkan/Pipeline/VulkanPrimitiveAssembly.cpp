#include "GfxDriver/Drivers/Vulkan/Pipeline/VulkanPrimitiveAssembly.h"

#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Resources/IndexBuffer.h"
#include "GfxDriver/Resources/VertexBuffer.h"

namespace gfx {

namespace {

VkFormat attr_type_to_vk_format(BaseTypeGLSL* attr_type) {
  CHECK(attr_type);
  switch (attr_type->baseType()) {
    case BufferAttrType::kDouble:
      switch (attr_type->numComponents()) {
        case 1:
          return VK_FORMAT_R64_SFLOAT;
        case 2:
          return VK_FORMAT_R64G64_SFLOAT;
        case 3:
          return VK_FORMAT_R64G64B64_SFLOAT;
        case 4:
          return VK_FORMAT_R64G64B64A64_SFLOAT;
        default:
          CHECK(false);
      }
      break;
    case BufferAttrType::kInt64:
      switch (attr_type->numComponents()) {
        case 1:
          return VK_FORMAT_R64_SINT;
        case 2:
          return VK_FORMAT_R64G64_SINT;
        case 3:
          return VK_FORMAT_R64G64B64_SINT;
        case 4:
          return VK_FORMAT_R64G64B64A64_SINT;
        default:
          CHECK(false);
      }
      break;
    case BufferAttrType::kUint64:
      switch (attr_type->numComponents()) {
        case 1:
          return VK_FORMAT_R64_UINT;
        case 2:
          return VK_FORMAT_R64G64_UINT;
        case 3:
          return VK_FORMAT_R64G64B64_UINT;
        case 4:
          return VK_FORMAT_R64G64B64A64_UINT;
        default:
          CHECK(false);
      }
      break;
    case BufferAttrType::kInt:
      switch (attr_type->numComponents()) {
        case 1:
          return VK_FORMAT_R32_SINT;
        case 2:
          return VK_FORMAT_R32G32_SINT;
        case 3:
          return VK_FORMAT_R32G32B32_SINT;
        case 4:
          return VK_FORMAT_R32G32B32A32_SINT;
        default:
          CHECK(false);
      }
      break;
    case BufferAttrType::kUint:
      switch (attr_type->numComponents()) {
        case 1:
          return VK_FORMAT_R32_UINT;
        case 2:
          return VK_FORMAT_R32G32_UINT;
        case 3:
          return VK_FORMAT_R32G32B32_UINT;
        case 4:
          return VK_FORMAT_R32G32B32A32_UINT;
        default:
          CHECK(false);
      }
      break;
    case BufferAttrType::kFloat:
      switch (attr_type->numComponents()) {
        case 1:
          return VK_FORMAT_R32_SFLOAT;
        case 2:
          return VK_FORMAT_R32G32_SFLOAT;
        case 3:
          return VK_FORMAT_R32G32B32_SFLOAT;
        case 4:
          return VK_FORMAT_R32G32B32A32_SFLOAT;
        default:
          CHECK(false);
      }
      break;
    default:
      CHECK(false);
  }
  return VK_FORMAT_UNDEFINED;
}

VkPrimitiveTopology primitive_topology_to_vk_primitive_topology(
    PrimitiveTopology topology) {
  switch (topology) {
    case PrimitiveTopology::kPointList:
      return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
    case PrimitiveTopology::kLineList:
      return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
    case PrimitiveTopology::kLineStrip:
      return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
    case PrimitiveTopology::kTriangleList:
      return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    case PrimitiveTopology::kTriangleStrip:
      return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    case PrimitiveTopology::kTriangleFan:
      return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN;
    case PrimitiveTopology::kLineListAdjacency:
      return VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY;
    case PrimitiveTopology::kLineStripAdjacency:
      return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP_WITH_ADJACENCY;
    case PrimitiveTopology::kTriangleListAdjacency:
      return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_WITH_ADJACENCY;
    case PrimitiveTopology::kTriangleStripAdjacency:
      return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_WITH_ADJACENCY;
  }
  UNREACHABLE();
  return VK_PRIMITIVE_TOPOLOGY_MAX_ENUM;
}

}  // namespace

VulkanPrimitiveAssembly::VulkanPrimitiveAssembly(
    const DeviceContext& device_ctx,
    std::string_view resource_tracking_string,
    const PrimitiveTopology topology,
    const Material& material,
    const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
    const IndexBuffer* ibo)
    : PrimitiveAssembly(topology, vbo_layout_attr_to_shader_attr_map, ibo)
    , one_vertex_count_to_rule_them_all_(0U)
    , one_index_count_to_rule_them_all_(0U) {
  // init
  init(material, vbo_layout_attr_to_shader_attr_map, ibo);

  // make this PA dependent on the given VBOs and IBO
  for (auto& item : vbo_layout_attr_to_shader_attr_map) {
    addDependency(item.first.first);
  }
  if (ibo) {
    addDependency(ibo);
  }
}

VulkanPrimitiveAssembly::VulkanPrimitiveAssembly(
    const DeviceContext& device_ctx,
    std::string_view resource_tracking_string,
    const PrimitiveTopology topology,
    const Material& material,
    const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
    const VboLayoutAttrToShaderAttrMap& instances_attr_map,
    const uint32_t num_instances_per_attr,
    const IndexBuffer* instanced_ibo)
    : PrimitiveAssembly(topology)
    , one_vertex_count_to_rule_them_all_(0U)
    , one_index_count_to_rule_them_all_(0U) {
  CHECK(false) << "VulkanPrimitiveAssembly does not support instancing yet!";
}

VulkanPrimitiveAssembly::~VulkanPrimitiveAssembly() {
  shutdown();
}

void VulkanPrimitiveAssembly::init(
    const Material& material,
    const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
    const IndexBuffer* ibo) {
  // reset
  attribute_descriptions_.clear();

  // what do we do if there is more than one VBO?
  // probably need a BindingDescription per VBO?
  // just handle one VBO for now
  // @TODO support multiple VBOs and Sequential Buffers
  CHECK(vbo_layout_attr_to_shader_attr_map.size() == 1);

  // hence, we assume a single Interleaved VBO, so
  // the stride will be the same for all attributes
  uint32_t one_stride_to_rule_them_all = 0U;

  // capture the index count
  one_index_count_to_rule_them_all_ = ibo ? ibo->numItems() : 0U;

  // iterate map
  for (auto const& item : vbo_layout_attr_to_shader_attr_map) {
    auto const& vbo_layout = item.first;
    auto const& attr_pairs = item.second;

    // must have a VBO
    CHECK(vbo_layout.first);
    CHECK(vbo_layout.first->getType() == BufferType::kVertexBuffer);
    auto const* vbo = static_cast<const VertexBuffer*>(vbo_layout.first);

    // get the layout
    // if one is not passed in, just use the first one the LM knows about
    // this will be the case in embedded-data mode
    auto layout = vbo_layout.second;
    if (layout == nullptr) {
      layout = vbo->getLayoutManager().getBufferLayoutAtIndex(0);
    }
    CHECK(layout);

    // only support interleaved layouts for now
    // @TODO support sequential
    CHECK(layout->getLayoutType() == BufferLayoutType::kInterleaved);

    // capture the vertex count
    // @TODO support multiple VBOs
    one_vertex_count_to_rule_them_all_ = vbo->getLayoutManager().numItems(layout);

    // must have some attributes
    CHECK(attr_pairs.size());

    // get the layout details
    auto layout_data = vbo->getLayoutManager().getBufferLayoutDataToUse(
        layout, "Cannot bind vertex buffer to shader. ");

    // lambda for the layout to call for each attribute
    auto bind_attribute = [this, &one_stride_to_rule_them_all](
                              gfx::BaseTypeGLSL* attr_type,
                              uint32_t location,
                              uint64_t stride,
                              uint64_t offset,
                              uint32_t num_instances) {
      // append a description for this attribute
      VkVertexInputAttributeDescription attribute_description = {};
      attribute_description.binding = 0;
      attribute_description.location = location;
      attribute_description.format = attr_type_to_vk_format(attr_type);
      attribute_description.offset = static_cast<uint32_t>(offset);
      attribute_descriptions_.push_back(attribute_description);

      // capture stride and enforce that it is the same for all attributes
      if (one_stride_to_rule_them_all == 0U) {
        one_stride_to_rule_them_all = stride;
      } else {
        CHECK(one_stride_to_rule_them_all == stride)
            << "Stride not consistent! (" << stride << " vs "
            << one_stride_to_rule_them_all << ")";
      }
    };

    // tell the layout to process the attributes using the above lambda
    for (auto& attr_pair : attr_pairs) {
      layout_data.layout->bindToMaterial(bind_attribute,
                                         material,
                                         layout_data.used_bytes,
                                         layout_data.offset_bytes,
                                         attr_pair.first,
                                         attr_pair.second,
                                         1);
    }
  }

  // binding description
  // @TODO probably need one of these per VBO
  // for now we only handle one VBO
  binding_description_ = {};
  binding_description_.binding = 0;
  binding_description_.stride = one_stride_to_rule_them_all;
  binding_description_.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

  // vertex input state
  vertex_input_state_ci_ = {};
  vertex_input_state_ci_.sType =
      VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
  vertex_input_state_ci_.vertexBindingDescriptionCount = 1;
  vertex_input_state_ci_.vertexAttributeDescriptionCount =
      static_cast<uint32_t>(attribute_descriptions_.size());
  vertex_input_state_ci_.pVertexBindingDescriptions = &binding_description_;
  vertex_input_state_ci_.pVertexAttributeDescriptions = attribute_descriptions_.data();

  // input assembly state
  input_assembly_state_ci_ = {};
  input_assembly_state_ci_.sType =
      VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
  input_assembly_state_ci_.topology =
      primitive_topology_to_vk_primitive_topology(getTopology());
  input_assembly_state_ci_.primitiveRestartEnable = VK_FALSE;
}

void VulkanPrimitiveAssembly::shutdown() {}

uint32_t VulkanPrimitiveAssembly::numVertices() const {
  return one_vertex_count_to_rule_them_all_;
}

uint32_t VulkanPrimitiveAssembly::numIndices() const {
  return one_index_count_to_rule_them_all_;
}

uint32_t VulkanPrimitiveAssembly::numInstances() const {
  return 1;  // ?
}

bool VulkanPrimitiveAssembly::isDirty() const {
  return true;  // ?
}

void VulkanPrimitiveAssembly::markDirty() {
  // ?
}

}  // namespace gfx
