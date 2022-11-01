#include "Tests/RenderTests/Utils/MeshUtils.h"

#include <cmath>

namespace gfx {

// MeshImpl
template <uint32_t NUM_ATTRS>
class MeshImpl : public Mesh {
 public:
  using Vertex = std::array<float, NUM_ATTRS>;
  using Attribute = std::pair<std::string, BufferAttrType>;
  using VertexResources = std::tuple<InterleavedBufferLayoutShPtr, BufferWrapperUqPtr>;
  using IndexedResources =
      std::tuple<InterleavedBufferLayoutShPtr, BufferWrapperUqPtr, BufferWrapperUqPtr>;

  ~MeshImpl() override = default;

  const float* vertexData() const override {
    return reinterpret_cast<const float*>(vertices_.data());
  }
  const size_t vertexDataSize() const override {
    return vertices_.size() * NUM_ATTRS * sizeof(float);
  }
  const std::vector<uint32_t>& getIndices() const override { return indices_; }
  const std::vector<Attribute>& getAttributes() const override { return attrs_; }
  const uint32_t getNumAttrs() const override { return NUM_ATTRS; }

  void clear() override {
    vertices_.clear();
    indices_.clear();
    attrs_.clear();
  }

  uint32_t numVertices() const override { return vertices_.size(); }
  uint32_t numIndices() const override { return indices_.size(); }
  uint32_t numTriangles() const override { return indices_.size() / 3; }

  void addVertex(const std::vector<float>& v) override {
    CHECK_EQ(v.size(), NUM_ATTRS);
    vertices_.emplace_back(Vertex{});
    std::copy(v.begin(), v.end(), vertices_.back().begin());
  }

  // returns {number of vertices added, offset of first vertex}
  std::pair<uint32_t, uint32_t> addVertices(const std::vector<float>& vertices) override {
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

  void addIndex(uint32_t i) override { indices_.emplace_back(i); }

  void setIndices(std::vector<uint32_t> indices) override {
    indices_ = std::move(indices);
  }

  void addTriangle(uint32_t a, uint32_t b, uint32_t c) override {
    indices_.emplace_back(a);
    indices_.emplace_back(b);
    indices_.emplace_back(c);
  }

  void addQuad(uint32_t a, uint32_t b, uint32_t c, uint32_t d) override {
    indices_.emplace_back(a);
    indices_.emplace_back(b);
    indices_.emplace_back(c);
    indices_.emplace_back(a);
    indices_.emplace_back(c);
    indices_.emplace_back(d);
  }

  void addAttributes(const std::vector<Attribute>& attrs) override {
    for (const auto& attr : attrs) {
      attrs_.push_back(attr);
    }
    // TODO: better attribute management, including checking that the
    // float attributes match NUM_ATTRS
    // TODO: More explicit handling of position vs other attrs
  }

  void appendMesh(const Mesh& src,
                  const std::vector<float>& position_offsets,
                  const float scale) override {
    CHECK_EQ(src.getNumAttrs(), NUM_ATTRS);
    CHECK(static_cast<const MeshImpl&>(src).attrs_ == attrs_);
    uint32_t num_position_components = position_offsets.size();
    CHECK_LE(num_position_components, NUM_ATTRS);

    // append vertices
    uint32_t start_vertex = vertices_.size();
    vertices_.resize(vertices_.size() + src.numVertices());
    auto* src_vertices = src.vertexData();
    for (uint32_t v = 0; v < src.numVertices(); ++v) {
      auto const* sv = &src_vertices[v * NUM_ATTRS];
      auto& dv = vertices_[v + start_vertex];
      for (uint32_t pi = 0; pi < NUM_ATTRS; ++pi) {
        if (pi < num_position_components) {
          dv[pi] = sv[pi] * scale + position_offsets[pi];
        } else {
          dv[pi] = sv[pi];
        }
      }
    }

    // append indices
    auto const& src_indices = src.getIndices();
    uint32_t start_index = indices_.size();
    indices_.resize(indices_.size() + src.numIndices());
    for (uint32_t i = 0; i < src.numIndices(); ++i) {
      indices_[i + start_index] = src_indices[i] + start_vertex;
    }
  }

  VertexResources buildVertexResources(ResourceManager& resource_mgr,
                                       const std::string& name,
                                       BufferUsageBits extra_usage_bits) const override {
    auto vertex_buffer_wrapper =
        resource_mgr.createBuffer(name + " VBO",
                                  {BufferType::kVertexBuffer,
                                   0,
                                   // because we'll be using the createWithLayout()
                                   // method, we need usage set to TransferDestBit.
                                   BufferUsageBits::kTransferDestBit | extra_usage_bits,
                                   BufferAccessType::kDeviceLocal,
                                   BufferAccessFreq::kDynamic});

    CHECK(vertex_buffer_wrapper != nullptr);

    auto buffer_layout = std::make_shared<InterleavedBufferLayout>();
    CHECK(buffer_layout != nullptr);
    for (auto const& [name, type] : attrs_) {
      buffer_layout->addAttribute(name, type);
    }

    auto* vertex_buffer = static_cast<VertexBuffer*>(vertex_buffer_wrapper.get());
    vertex_buffer->createWithLayout(vertexData(), vertexDataSize(), buffer_layout);

    return {std::move(buffer_layout), std::move(vertex_buffer_wrapper)};
  }

  IndexedResources buildResources(ResourceManager& resource_mgr,
                                  const std::string& name,
                                  BufferUsageBits extra_usage_bits) const override {
    auto [buffer_layout, vertex_buffer_wrapper] =
        buildVertexResources(resource_mgr, name, extra_usage_bits);
    auto index_buffer_wrapper = resource_mgr.createIndexBuffer(
        name + " IBO",
        {this->getIndices(), BufferUsageBits::kTransferDestBit | extra_usage_bits});

    return {std::move(buffer_layout),
            std::move(vertex_buffer_wrapper),
            std::move(index_buffer_wrapper)};
  }

 private:
  std::vector<Vertex> vertices_;
  std::vector<uint32_t> indices_;
  std::vector<Attribute> attrs_;
};

template <>
std::unique_ptr<Mesh> make_mesh<2>() {
  return std::make_unique<MeshImpl<2>>();
}

template <>
std::unique_ptr<Mesh> make_mesh<3>() {
  return std::make_unique<MeshImpl<3>>();
}

template <>
std::unique_ptr<Mesh> make_mesh<6>() {
  return std::make_unique<MeshImpl<6>>();
}

std::unique_ptr<Mesh> build_uv_sphere(uint32_t meridians,
                                      uint32_t parallels,
                                      bool build_normals) {
  constexpr double kPI = 3.14159265358979323846;

  std::unique_ptr<Mesh> mesh;
  if (build_normals) {
    mesh = make_mesh<6>();
  } else {
    mesh = make_mesh<3>();
  }

  if (build_normals) {
    mesh->addVertex({0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f});
  } else {
    mesh->addVertex({0.0f, 1.0f, 0.0f});
  }

  for (uint32_t j = 0; j < parallels - 1; ++j) {
    double polar = kPI * double(j + 1) / double(parallels);
    double sp = std::sin(polar);
    double cp = std::cos(polar);
    for (uint32_t i = 0; i < meridians; ++i) {
      double azimuth = 2.0 * kPI * double(i) / double(meridians);
      double sa = std::sin(azimuth);
      double ca = std::cos(azimuth);
      double x = sp * ca;
      double y = cp;
      double z = sp * sa;
      if (build_normals) {
        mesh->addVertex({(float)x, (float)y, (float)z, (float)x, (float)y, (float)z});
      } else {
        mesh->addVertex({(float)x, (float)y, (float)z});
      }
    }
  }

  if (build_normals) {
    mesh->addVertex({0.0f, -1.0f, 0.0f, 0.0f, -1.0, 0.0f});
  } else {
    mesh->addVertex({0.0f, -1.0f, 0.0f});
  }

  // cap
  for (uint32_t i = 0; i < meridians; ++i) {
    uint32_t a = i + 1;
    uint32_t b = (i + 1) % meridians + 1;
    mesh->addTriangle(b, a, 0);
  }

  // body
  for (uint32_t j = 0; j < parallels - 2; ++j) {
    uint32_t a_start = j * meridians + 1;
    uint32_t b_start = (j + 1) * meridians + 1;
    for (uint32_t i = 0; i < meridians; ++i) {
      uint32_t a = a_start + i;
      uint32_t a1 = a_start + (i + 1) % meridians;
      uint32_t b = b_start + i;
      uint32_t b1 = b_start + (i + 1) % meridians;
      mesh->addQuad(a, a1, b1, b);
    }
  }

  // cap
  for (uint32_t i = 0; i < meridians; ++i) {
    uint32_t a = i + meridians * (parallels - 2) + 1;
    uint32_t b = (i + 1) % meridians + meridians * (parallels - 2) + 1;
    mesh->addTriangle(mesh->numVertices() - 1, a, b);
  }

  mesh->addAttributes({{"in_position", BufferAttrType::kVec3f}});
  if (build_normals) {
    mesh->addAttributes({{"in_normal", BufferAttrType::kVec3f}});
  }

  return mesh;
}

std::unique_ptr<Mesh> build_cube(bool build_normals) {
  if (build_normals) {
    // clang-format off
    static std::vector<float> vertices = {
      // -z plane
      -1.0f, -1.0f, -1.0f,  0.0f,  0.0f, -1.0f,
      -1.0f,  1.0f, -1.0f,  0.0f,  0.0f, -1.0f,
       1.0f, -1.0f, -1.0f,  0.0f,  0.0f, -1.0f,
       1.0f,  1.0f, -1.0f,  0.0f,  0.0f, -1.0f,
      // +z plane
      -1.0f, -1.0f,  1.0f,  0.0f,  0.0f,  1.0f,
      -1.0f,  1.0f,  1.0f,  0.0f,  0.0f,  1.0f,
       1.0f, -1.0f,  1.0f,  0.0f,  0.0f,  1.0f,
       1.0f,  1.0f,  1.0f,  0.0f,  0.0f,  1.0f,
      // -x plane
      -1.0f, -1.0f, -1.0f, -1.0f,  0.0f,  0.0f,
      -1.0f,  1.0f, -1.0f, -1.0f,  0.0f,  0.0f,
      -1.0f, -1.0f,  1.0f, -1.0f,  0.0f,  0.0f,
      -1.0f,  1.0f,  1.0f, -1.0f,  0.0f,  0.0f,
      // +x plane
       1.0f, -1.0f, -1.0f,  1.0f,  0.0f,  0.0f,
       1.0f,  1.0f, -1.0f,  1.0f,  0.0f,  0.0f,
       1.0f, -1.0f,  1.0f,  1.0f,  0.0f,  0.0f,
       1.0f,  1.0f,  1.0f,  1.0f,  0.0f,  0.0f,
      // -y plane
      -1.0f, -1.0f, -1.0f, -1.0f,  0.0f,  0.0f,
       1.0f, -1.0f, -1.0f, -1.0f,  0.0f,  0.0f,
      -1.0f, -1.0f,  1.0f, -1.0f,  0.0f,  0.0f,
       1.0f, -1.0f,  1.0f, -1.0f,  0.0f,  0.0f,
      // +y plane
      -1.0f,  1.0f, -1.0f,  1.0f,  0.0f,  0.0f,
       1.0f,  1.0f, -1.0f,  1.0f,  0.0f,  0.0f,
      -1.0f,  1.0f,  1.0f,  1.0f,  0.0f,  0.0f,
       1.0f,  1.0f,  1.0f,  1.0f,  0.0f,  0.0f,
    };

    static std::vector<uint32_t> indices = {0, 1, 2, 2, 1, 3,
                                            6, 5, 4, 7, 5, 6,
                                            10, 9, 8, 11, 9, 10,
                                            12, 13, 14, 14, 13, 15,
                                            16, 17, 18, 18, 17, 19,
                                            22, 21, 20, 23, 21, 22};

    // clang-format on
    auto mesh_ptr = std::make_unique<MeshImpl<6>>();
    mesh_ptr->addVertices(vertices);
    mesh_ptr->setIndices(indices);
    mesh_ptr->addAttributes(
        {{"in_position", BufferAttrType::kVec3f}, {"in_normal", BufferAttrType::kVec3f}});
    return mesh_ptr;
  } else {
    // clang-format off
    static std::vector<float> vertices = {
        -1.0f, -1.0f, -1.0f,
        -1.0f,  1.0f, -1.0f,
         1.0f, -1.0f, -1.0f,
         1.0f,  1.0f, -1.0f,
         1.0f, -1.0f,  1.0f,
         1.0f,  1.0f,  1.0f,
        -1.0f, -1.0f,  1.0f,
        -1.0f,  1.0f,  1.0f};

    static std::vector<uint32_t> indices = {0, 1, 2, 2, 1, 3,
                                            2, 3, 4, 4, 3, 5,
                                            4, 5, 6, 6, 5, 7,
                                            6, 7, 0, 0, 7, 1,
                                            6, 0, 2, 2, 4, 6,
                                            7, 5, 3, 7, 3, 1};
    // clang-format on
    auto mesh_ptr = std::make_unique<MeshImpl<3>>();
    mesh_ptr->addVertices(vertices);
    mesh_ptr->setIndices(indices);
    mesh_ptr->addAttributes({{"in_position", BufferAttrType::kVec3f}});
    return mesh_ptr;
  }
}

MeshDrawData build_mesh_draw_data(ResourceManager& resource_mgr,
                                  const Mesh& mesh,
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

}  // namespace gfx
