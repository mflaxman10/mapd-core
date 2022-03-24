#include "Tests/RenderTests/Utils/MeshUtils.h"

#include <cmath>

namespace gfx {

constexpr double pi = 3.14159265358979323846;

Mesh<3> build_uv_sphere(uint32_t meridians, uint32_t parallels) {
  Mesh<3> mesh;

  mesh.addVertex({0.0f, 1.0f, 0.0f});

  for (uint32_t j = 0; j < parallels - 1; ++j) {
    double polar = pi * double(j + 1) / double(parallels);
    double sp = std::sin(polar);
    double cp = std::cos(polar);
    for (uint32_t i = 0; i < meridians; ++i) {
      double azimuth = 2.0 * pi * double(i) / double(meridians);
      double sa = std::sin(azimuth);
      double ca = std::cos(azimuth);
      double x = sp * ca;
      double y = cp;
      double z = sp * sa;
      mesh.addVertex({(float)x, (float)y, (float)z});
    }
  }

  mesh.addVertex({0.0f, -1.0f, 0.0f});

  // cap
  for (uint32_t i = 0; i < meridians; ++i) {
    uint32_t a = i + 1;
    uint32_t b = (i + 1) % meridians + 1;
    mesh.addTriangle(b, a, 0);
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
      mesh.addQuad(a, a1, b1, b);
    }
  }

  // cap
  for (uint32_t i = 0; i < meridians; ++i) {
    uint32_t a = i + meridians * (parallels - 2) + 1;
    uint32_t b = (i + 1) % meridians + meridians * (parallels - 2) + 1;
    mesh.addTriangle(mesh.numVertices() - 1, a, b);
  }

  mesh.addAttributes({{"in_position", BufferAttrType::kVec3f}});

  return mesh;
}

Mesh<3> build_cube() {
  static std::vector<float> vertices = {
      -1.0f, -1.0f, -1.0f, -1.0f, 1.0f, -1.0f, 1.0f,  -1.0f, -1.0f, 1.0f,  1.0f, -1.0f,
      1.0f,  -1.0f, 1.0f,  1.0f,  1.0f, 1.0f,  -1.0f, -1.0f, 1.0f,  -1.0f, 1.0f, 1.0f};

  static std::vector<uint32_t> indices = {0, 1, 2, 2, 1, 3, 2, 3, 4, 4, 3, 5,
                                          4, 5, 6, 6, 5, 7, 6, 7, 0, 0, 7, 1,
                                          6, 0, 2, 2, 4, 6, 7, 5, 3, 7, 3, 1};
  Mesh<3> mesh;
  mesh.addVertices(vertices);
  mesh.setIndices(indices);
  mesh.addAttributes({{"in_position", BufferAttrType::kVec3f}});
  return mesh;
}

}  // namespace gfx
