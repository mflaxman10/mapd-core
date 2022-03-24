#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "GfxDriver/Resources/BufferLayout.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/Resources/ResourcePtr.h"
#include "GfxDriver/Resources/VertexBuffer.h"
#include "Logger/Logger.h"

namespace gfx {

struct mat4x4 {
  float m[4][4];

  // Generate a perspective matrix intended for reversed depth testing (kGreaterOrEqual)
  // w and h are viewport width and height to compute aspect ratio
  // fov is in degrees
  // near and far are the world z near and far clipping distances (positive values)
  // camera is looking down -z axis
  void perspective(uint32_t w, uint32_t h, float fov, float near, float far) {
    constexpr double pi_over_180 = 3.14159265358979323846 / 180.0;
    zero();
    float s = static_cast<float>(w) / static_cast<float>(h);
    float g = 1.0f / std::tan(fov * 0.5 * pi_over_180);
    float A = near / (far - near);
    float B = far * near / (far - near);

    m[0][0] = g / s;
    m[1][1] = g;
    m[2][2] = A;
    m[3][2] = B;
    m[2][3] = -1.0f;
  }
  void identity() {
    zero();
    m[0][0] = 1.0f;
    m[1][1] = 1.0f;
    m[2][2] = 1.0f;
    m[3][3] = 1.0f;
  }
  void zero() { std::memset(m, 0, 16 * sizeof(float)); }
};

// Mesh class able to build vertex and index buffers with arbitrary
// number of float attributes
template <uint32_t NUM_ATTRS>
class Mesh {
 public:
  using Vertex = std::array<float, NUM_ATTRS>;
  using Attribute = std::pair<std::string, BufferAttrType>;
  using VertexResources = std::tuple<InterleavedBufferLayoutShPtr, BufferWrapperUqPtr>;
  using IndexedResources =
      std::tuple<InterleavedBufferLayoutShPtr, BufferWrapperUqPtr, BufferWrapperUqPtr>;

  const float* vertexData() const {
    return reinterpret_cast<const float*>(vertices_.data());
  }
  const size_t vertexDataSize() const {
    return vertices_.size() * NUM_ATTRS * sizeof(float);
  }
  const uint32_t* const indexData() { return indices_.data(); }
  const std::vector<uint32_t>& getIndices() const { return indices_; }
  const std::vector<Attribute>& getAttributes() const { return attrs_; }

  void clear() {
    vertices_.clear();
    indices_.clear();
    attrs_.clear();
  }

  uint32_t numVertices() const { return vertices_.size(); }
  uint32_t numIndices() const { return indices_.size(); }
  uint32_t numTriangles() const { return indices_.size() / 3; }

  void addVertex(std::array<float, NUM_ATTRS> v) { vertices_.emplace_back(v); }

  // returns the offset of the first vertex and number of vertices added
  std::pair<uint32_t, uint32_t> addVertices(const std::vector<float>& vertices) {
    uint32_t first_vertex = vertices_.size();
    auto num_values = vertices.size();
    CHECK_EQ(num_values % NUM_ATTRS, 0u);

    for (uint32_t value_index = 0; value_index < num_values; value_index += NUM_ATTRS) {
      Vertex vertex;
      for (uint32_t attr_index = 0; attr_index < NUM_ATTRS; ++attr_index) {
        vertex[attr_index] = vertices[value_index + attr_index];
      }
      vertices_.emplace_back(vertex);
    }
    return {num_values / NUM_ATTRS, first_vertex};
  }

  void addIndex(uint32_t i) { indices_.emplace_back(i); }

  void setIndices(const std::vector<uint32_t>& indices) { indices_ = indices; }

  void addTriangle(uint32_t a, uint32_t b, uint32_t c) {
    indices_.emplace_back(a);
    indices_.emplace_back(b);
    indices_.emplace_back(c);
  }

  void addQuad(uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    indices_.emplace_back(a);
    indices_.emplace_back(b);
    indices_.emplace_back(c);
    indices_.emplace_back(a);
    indices_.emplace_back(c);
    indices_.emplace_back(d);
  }

  void addAttributes(const std::vector<Attribute>& attrs) {
    for (const auto& attr : attrs) {
      attrs_.push_back(attr);
    }
  }

  VertexResources buildVertexResources(ResourceManager& resource_mgr,
                                       const std::string& name) const {
    auto vertex_buffer_wrapper =
        resource_mgr.createBuffer(name + " VBO",
                                  {BufferType::kVertexBuffer,
                                   0,
                                   // because we'll be using the createWithLayout()
                                   // method, we need usage set to TransferDestBit.
                                   BufferUsageBits::kTransferDestBit,
                                   BufferAccessType::kDeviceLocal,
                                   BufferAccessFreq::kDynamic});

    CHECK(vertex_buffer_wrapper != nullptr);

    auto buffer_layout = std::make_shared<InterleavedBufferLayout>();
    CHECK(buffer_layout != nullptr);
    for (auto const& attr : attrs_) {
      buffer_layout->addAttribute(attr.first, attr.second);
    }

    auto* vertex_buffer = static_cast<VertexBuffer*>(vertex_buffer_wrapper.get());
    vertex_buffer->createWithLayout(vertexData(), vertexDataSize(), buffer_layout);

    return {std::move(buffer_layout), std::move(vertex_buffer_wrapper)};
  }

  IndexedResources buildResources(ResourceManager& resource_mgr,
                                  const std::string& name = "Test") const {
    auto [buffer_layout, vertex_buffer_wrapper] =
        buildVertexResources(resource_mgr, name);
    auto index_buffer_wrapper =
        resource_mgr.createIndexBuffer(name + " IBO", {this->getIndices()});

    return {std::move(buffer_layout),
            std::move(vertex_buffer_wrapper),
            std::move(index_buffer_wrapper)};
  }

 private:
  std::vector<Vertex> vertices_;
  std::vector<uint32_t> indices_;
  std::vector<Attribute> attrs_;
};

// Data required to draw the Mesh given a compatible Pipeline
struct MeshDrawData {
  gfx::InterleavedBufferLayoutShPtr layout;

  // Buffer resources (must be explicitly destroyed)
  gfx::BufferWrapperUqPtr vbo_wrapper;
  gfx::BufferWrapperUqPtr ibo_wrapper;
  // Convenience pointers
  gfx::VertexBuffer* vbo{nullptr};
  gfx::IndexBuffer* ibo{nullptr};

  gfx::PrimitiveAssemblyUqPtr pa;
  uint32_t num_indices{0};
};

// Generate all resources required to render mesh using resource_mgr
// name will serve as a base for Resource names
// material_attr_names pairs vertex attributes with Mesh attributes in PrimitiveAssembly
// reference_material MUST consume the named vertex attributes
// Caller takes ownership of resources and MUST destroy vbo_wrapper and ibo_wrapper
template <uint32_t NUM_ATTRS>
MeshDrawData build_mesh_draw_data(ResourceManager& resource_mgr,
                                  const Mesh<NUM_ATTRS>& mesh,
                                  const std::string& name,
                                  const std::vector<std::string>& material_attr_names,
                                  Material& reference_material) {
  MeshDrawData mesh_data;

  std::tie(mesh_data.layout, mesh_data.vbo_wrapper, mesh_data.ibo_wrapper) =
      mesh.buildResources(resource_mgr, name);
  mesh_data.vbo = static_cast<VertexBuffer*>(mesh_data.vbo_wrapper.get());
  mesh_data.ibo = static_cast<IndexBuffer*>(mesh_data.ibo_wrapper.get());
  mesh_data.num_indices = mesh.numIndices();

  // Build mesh / material attribute name pairs
  auto const& mesh_attrs = mesh.getAttributes();
  uint32_t num_attrs = mesh_attrs.size();
  CHECK_EQ(num_attrs, material_attr_names.size());
  VboAttrToShaderAttrPairs attr_pairs;
  for (uint32_t i = 0; i < num_attrs; ++i) {
    attr_pairs.push_back({mesh_attrs[i].first, material_attr_names[i]});
  }

  PrimitiveAssemblyAttrInfo attr_info = {{mesh_data.vbo, mesh_data.layout},
                                         std::move(attr_pairs)};
  mesh_data.pa = resource_mgr.createPrimitiveAssembly(name,
                                                      PrimitiveTopology::kTriangleList,
                                                      reference_material,
                                                      attr_info,
                                                      mesh_data.ibo);

  return mesh_data;
}

// UV style sphere mesh builder
Mesh<3> build_uv_sphere(uint32_t meridians, uint32_t parallels);

// Cube mesh builder
Mesh<3> build_cube();

}  // namespace gfx
