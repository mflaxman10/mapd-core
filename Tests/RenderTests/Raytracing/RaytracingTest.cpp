#include "Tests/RenderTests/GfxDriver/GfxDriverTestFixtures.h"

#include <memory>
#include <string>

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Pipeline/ShaderBindingTable.h"
#include "GfxDriver/Render/Camera.h"
#include "GfxDriver/Resources/AccelerationStructure.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/Resources/Texture.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "Tests/RenderTests/Utils/AttachmentUtils.h"
#include "Tests/RenderTests/Utils/GoldenImage.h"
#include "Tests/RenderTests/Utils/MeshUtils.h"
#include "Tests/RenderTests/Utils/ShaderUtils.h"
#include "Tests/TestHelpers.h"

namespace GfxDriverTests {

// Render dimensions for all tests (golden images 400x300)
static constexpr uint32_t render_width = 400;
static constexpr uint32_t render_height = 300;

// Flag to force writing of all golden image files
static constexpr bool regenerate_golden_images = false;

// File paths
namespace {
static std::string g_golden_images_path(std::string(RENDER_TESTS_PATH) +
                                        "Raytracing/golden_images/");
static std::string g_shaders_path(std::string(RENDER_TESTS_PATH) + "Raytracing/shaders/");

// static std::string_view kFlushName{"RaytracingTest"};
}  // namespace

//
// RaytracingTestShaderLibrary
//
class RaytracingTestShaderLibrary {
 public:
  static void init(Library& library) {
    library.addFromManifestFile("ShaderManifest.json", g_shaders_path);
  }
};

//
// RaytracingTestBase fixture template
//
template <typename GTEST_BASE,
          typename DRIVER_TYPE,
          typename SHADER_LIBRARY = RaytracingTestShaderLibrary>
class RaytracingTestBase
    : public DeviceContextTest<GTEST_BASE, DRIVER_TYPE, SHADER_LIBRARY> {
 protected:
  using Base = DeviceContextTest<GTEST_BASE, DRIVER_TYPE, SHADER_LIBRARY>;

  void SetUp() override {
    Base::SetUp();
    golden_image_ = std::make_unique<GoldenImage>(
        g_golden_images_path, this->driver_->getType(), regenerate_golden_images);
  }
  void TearDown() override { Base::TearDown(); }

  std::unique_ptr<GoldenImage> golden_image_;
};

using RaytracingTest = RaytracingTestBase<::testing::Test, VulkanDriver>;

TEST_F(RaytracingTest, DrawOneSphere) {
  static constexpr std::string_view kTestName = "DrawOneSphere";

  auto& device = *this->device_contexts_[0];

  // Skip test if device does not support raytracing
  if (!any_bits_set(device.getCapabilityBits() & DeviceCapabilityBits::kRaytracing)) {
    GTEST_SKIP() << "Device does not support raytracing";
  }

  // Resources
  auto& resource_mgr = device.getResourceManager();

  auto output_texture = resource_mgr.createTexture(kTestName,
                                                   render_width,
                                                   render_height,
                                                   1,
                                                   PixelFormat::kRGBA8,
                                                   1,
                                                   false,
                                                   ImageUsageBits::kStorageBit,
                                                   default_texture_sampler_state_nearest);

  output_texture->clearPixels();

  // Generate shader spir-v
  auto const& shader_mgr = this->gfx_context_->getShaderManager();
  auto caches = shader_mgr.createCacheVectorFromTemplate(
      {{"RaytracingTest/DrawOneSphere.raygen"},
       {"RaytracingTest/DrawOneSphere.miss"},
       {"RaytracingTest/DrawOneSphere.closest"}});
  ASSERT_TRUE(validate_shader_caches(caches));

  // Material
  auto material = resource_mgr.createMaterial(kTestName, caches);

  // Geometry
  auto sphere = build_uv_sphere(32, 32, true);
  auto [mesh_layout, mesh_vbo, mesh_ibo] =
      sphere->buildResources(resource_mgr,
                             "sphere",
                             BufferUsageBits::kDeviceAddressBit |
                                 BufferUsageBits::kAccelerationStructureReadOnlyBit);
  auto vertex_stride = mesh_layout->getNumBytesPerItem();

  // Create acceleration structure builder
  auto accel_builder = resource_mgr.createAccelerationStructureBuilder();

  //
  // Bottom level acceleration structure
  //
  resource_ptr<AccelerationStructure> blas;
  EXPECT_THROW(blas = resource_mgr.createBottomLevelAccelerationStructure("Test BLAS",
                                                                          *accel_builder),
               RenderError)
      << "Expected throw due to no empty BLAS";

  ASSERT_NO_THROW(accel_builder->addTriangleData({*mesh_vbo,
                                                  sphere->numVertices(),
                                                  vertex_stride,
                                                  *mesh_ibo,
                                                  sphere->numIndices(),
                                                  nullptr,
                                                  sphere->numTriangles()}));

  ASSERT_NO_THROW(blas = resource_mgr.createBottomLevelAccelerationStructure(
                      "Test BLAS", *accel_builder));

  //
  // Top level acceleration structure
  //
  resource_ptr<AccelerationStructure> tlas;
  BufferWrapperUqPtr instances_buffer;
  EXPECT_THROW(tlas = resource_mgr.createTopLevelAccelerationStructure(
                   "Test TLAS", *accel_builder, *instances_buffer),
               RenderError)
      << "Expected throw due to no empty TLAS";

  ASSERT_NO_THROW(
      accel_builder->addInstanceData(glm::mat4x3{1}, blas->getDeviceAddress()));

  // Create required instances buffer
  // TODO(scb): resolve ownership over this buffer (retain in Builder?)
  instances_buffer = resource_mgr.createBuffer(
      "instance data",
      {BufferType::kShaderStorageBuffer,
       accel_builder->getInstancesBufferSize(),
       BufferUsageBits::kTransferDestBit | BufferUsageBits::kDeviceAddressBit |
           BufferUsageBits::kAccelerationStructureReadOnlyBit});

  ASSERT_NO_THROW(tlas = resource_mgr.createTopLevelAccelerationStructure(
                      "Test TLAS", *accel_builder, *instances_buffer));

  // Camera
  Camera camera(Camera::Projection::kPerspective, Camera::Type::kLookAt);
  camera.setPerspectiveParams(
      60.0f, (float)render_width / (float)render_height, 0.1f, 512.0f);
  camera.setPosition({0.0f, 0.0f, 2.5f});
  camera.setTarget(glm::vec3{0.0f});

  material->setUniformAttribute("viewInverse", glm::inverse(camera.getViewTM()));
  material->setUniformAttribute("projInverse", glm::inverse(camera.getProjectionTM()));
  ASSERT_NO_THROW(material->setAccelerationStructureAttribute("topLevelAS", *tlas));
  material->setImageLoadStoreAttribute("outputImage", *output_texture);
  material->updateDescriptorSets();

  auto pipeline = resource_mgr.createRaytracingPipeline("test", *material, {});
  pipeline->create();

  auto const& shader_groups = pipeline->getShaderGroups();
  ASSERT_GT(shader_groups.size(), 0u);

  auto sbt = resource_mgr.createShaderBindingTable(*pipeline);

  auto& cmd_list = device.getCommandList();
  cmd_list.traceRays(*pipeline, *sbt, render_width, render_height, 1).flush("trace");

  // Compare to golden image
  EXPECT_TRUE(
      this->golden_image_->compare(*output_texture, "rt_sphere_test", false, 3, 1));

  // Cleanup resources
  resource_mgr.destroyPipeline(std::move(pipeline));
  resource_mgr.destroyAccelerationStructure(std::move(blas));
  resource_mgr.destroyAccelerationStructure(std::move(tlas));
  resource_mgr.destroyBuffer(std::move(instances_buffer));
  resource_mgr.destroyBuffer(std::move(mesh_vbo));
  resource_mgr.destroyBuffer(std::move(mesh_ibo));
  resource_mgr.destroyTexture(std::move(output_texture));
}

}  // namespace GfxDriverTests

int main(int argc, char* argv[]) {
  TestHelpers::init_logger_stderr_only(argc, argv);
  ::testing::InitGoogleTest(&argc, argv);

  int err{0};
  try {
    testing::FLAGS_gtest_death_test_style = "threadsafe";
    err = RUN_ALL_TESTS();
  } catch (const std::exception& e) {
    LOG(ERROR) << e.what();
  }

  return err;
}
