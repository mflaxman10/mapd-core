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
    , num_vertices_{0}
    , num_indices_{0}
    , num_instances_{1}
    , is_dirty_{false} {
  // there should be exactly one element in the map
  CHECK_EQ(vbo_layout_attr_to_shader_attr_map.size(), 1U);

  // unpack that element
  auto const& [vbo_and_layout, attr_pairs] = *vbo_layout_attr_to_shader_attr_map.begin();

  // init with just vertices data
  init(material, vbo_and_layout, attr_pairs, {nullptr, nullptr}, {}, ibo);

  // make this PA dependent on the given VBO and IBO
  addDependency(vbo_and_layout.first);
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
    , num_vertices_{0}
    , num_indices_{0}
    , num_instances_{1}
    , is_dirty_{false} {
  // there should be exactly one element in each map
  // and num_instances should be 1
  CHECK_EQ(instanced_attr_map.size(), 1U);
  CHECK_EQ(instances_attr_map.size(), 1U);
  CHECK_EQ(num_instances_per_attr, 1U);

  // unpack the one element in each map
  auto const& [vertices_vbo_and_layout, vertices_attr_pairs] =
      *instanced_attr_map.begin();
  auto const& [instances_vbo_and_layout, instances_attr_pairs] =
      *instances_attr_map.begin();

  // init with both vertices and instances data
  init(material,
       vertices_vbo_and_layout,
       vertices_attr_pairs,
       instances_vbo_and_layout,
       instances_attr_pairs,
       instanced_ibo);

  // make this PA dependent on the given VBOs and IBO
  addDependency(vertices_vbo_and_layout.first);
  addDependency(instances_vbo_and_layout.first);
  if (instanced_ibo) {
    addDependency(instanced_ibo);
  }
}

void VulkanPrimitiveAssembly::init(const Material& material,
                                   const VboAndLayoutPair& vertices_vbo_and_layout,
                                   const VboAttrToShaderAttrList& vertices_attr_pairs,
                                   const VboAndLayoutPair& instances_vbo_and_layout,
                                   const VboAttrToShaderAttrList& instances_attr_pairs,
                                   const IndexBuffer* ibo) {
  // reset
  attribute_descriptions_.clear();
  binding_descriptions_.clear();

  // capture the index count
  num_indices_ = ibo ? ibo->numItems() : 0U;

  auto process_vbo = [this, &material](const VboAndLayoutPair& vbo_and_layout,
                                       const VboAttrToShaderAttrList& attr_pairs,
                                       uint32_t& num_items,
                                       const uint32_t binding,
                                       const VkVertexInputRate vertex_input_rate) {
    // unpack and validate the VBO
    CHECK(vbo_and_layout.first);
    CHECK(vbo_and_layout.first->getType() == BufferType::kVertexBuffer);
    auto const* vbo = static_cast<const VertexBuffer*>(vbo_and_layout.first);

    // unpack the layout
    // if one is not passed in, just use the first one the LM knows about
    // this will be the case in embedded-data mode
    // @TODO support sequential layout
    auto layout = vbo_and_layout.second;
    if (layout == nullptr) {
      layout = vbo->getLayoutManager().getBufferLayoutAtIndex(0);
    }
    CHECK(layout);
    CHECK(layout->getLayoutType() == BufferLayoutType::kInterleaved);

    // capture the count
    num_items = vbo->getLayoutManager().numItems(layout);

    // get the layout details
    auto layout_data = vbo->getLayoutManager().getBufferLayoutDataToUse(
        layout, "Cannot bind vertex buffer to shader. ");

    // prepare to capture stride
    uint32_t the_stride = 0U;

    // lambda for the layout to call for each attribute
    auto bind_attribute = [this, &the_stride, binding](gfx::BaseTypeGLSL* attr_type,
                                                       uint32_t location,
                                                       uint64_t stride,
                                                       uint64_t offset,
                                                       uint32_t num_instances) {
      // append a description for this attribute
      VkVertexInputAttributeDescription attribute_description = {};
      attribute_description.binding = binding;
      attribute_description.location = location;
      attribute_description.format = attr_type_to_vk_format(attr_type);
      attribute_description.offset = static_cast<uint32_t>(offset);
      attribute_descriptions_.push_back(attribute_description);

      // capture stride and enforce that it is the same for all attributes
      if (the_stride == 0U) {
        the_stride = stride;
      } else {
        CHECK_EQ(the_stride, stride);
      }
    };

    // tell the layout to process the attributes using the above lambda
    for (auto& attr_pair : attr_pairs) {
      layout_data.layout->bindToMaterial(
          bind_attribute,
          material,
          layout_data.used_bytes,
          layout_data.offset_bytes,
          attr_pair.first,
          attr_pair.second,
          1);  // should this be num_instances_ ? but it's not used in the lambda!
    }

    // binding description
    VkVertexInputBindingDescription binding_description = {};
    binding_description.binding = binding;
    binding_description.stride = the_stride;
    binding_description.inputRate = vertex_input_rate;
    binding_descriptions_.push_back(binding_description);
  };

  // process vertices
  process_vbo(vertices_vbo_and_layout,
              vertices_attr_pairs,
              num_vertices_,
              0,
              VK_VERTEX_INPUT_RATE_VERTEX);

  // process instances, if required
  if (instances_vbo_and_layout.first) {
    process_vbo(instances_vbo_and_layout,
                instances_attr_pairs,
                num_instances_,
                1,
                VK_VERTEX_INPUT_RATE_INSTANCE);
  }

  // vertex input state
  vertex_input_state_ci_ = {};
  vertex_input_state_ci_.sType =
      VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
  vertex_input_state_ci_.vertexBindingDescriptionCount = binding_descriptions_.size();
  vertex_input_state_ci_.vertexAttributeDescriptionCount = attribute_descriptions_.size();
  vertex_input_state_ci_.pVertexBindingDescriptions = binding_descriptions_.data();
  vertex_input_state_ci_.pVertexAttributeDescriptions = attribute_descriptions_.data();

  // input assembly state
  input_assembly_state_ci_ = {};
  input_assembly_state_ci_.sType =
      VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
  input_assembly_state_ci_.topology =
      primitive_topology_to_vk_primitive_topology(getTopology());
  input_assembly_state_ci_.primitiveRestartEnable = VK_FALSE;
}

bool VulkanPrimitiveAssembly::isDirty() const {
  return is_dirty_;
}

void VulkanPrimitiveAssembly::markDirty() {
  is_dirty_ = true;
}

}  // namespace gfx
