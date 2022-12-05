#include "Tests/RenderTests/GfxDriver/GfxDriverTestFixtures.h"

#include <memory>
#include <random>
#include <string>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec4.hpp>

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Pipeline/ShaderBindingTable.h"
#include "GfxDriver/Render/Camera.h"
#include "GfxDriver/Render/LightManager.h"
#include "GfxDriver/Render/PBRMaterialManager.h"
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
// static std::string_view kFlushName{"RaytracingTest"};
}  // namespace

//
// RaytracingTestShaderLibrary
//
class RaytracingTestShaderLibrary {
 public:
  static void init(Library& library) {
    library.addFromManifestFile("ShaderManifest.json",
                                std::string(RENDER_TESTS_PATH) + "Raytracing/shaders/");
    library.addFromManifestFile("ShaderManifest.json",
                                std::string(GFX_DRIVER_PATH) + "Render/shaders/");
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

//
// DrawOneSphere
// Sphere with triangle color derived from barycentric coordinates
//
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
  pipeline->create(1);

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

//
// InstancingTest
//
// Complex shading with reflections and shadows
// - Test multiple instances in the TLAS
// - Reflection via raygen shader
// - Shadows via raycasts from closest hit shader
//
TEST_F(RaytracingTest, InstancingTest) {
  static constexpr std::string_view kTestName = "InstancingTest";

  auto& device = *this->device_contexts_[0];

  // Skip test if device does not support raytracing
  if (!any_bits_set(device.getCapabilityBits() & DeviceCapabilityBits::kRaytracing)) {
    GTEST_SKIP() << "Device does not support raytracing";
  }

  // Resources
  auto& resource_mgr = device.getResourceManager();

  // Result storage image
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

  auto builders = shader_mgr.createBuilderVector({{"RaytracingTest/Instancing.raygen"},
                                                  {"RaytracingTest/Instancing.miss"},
                                                  {"Shading/rtShadowsSimple.miss"},
                                                  {"RaytracingTest/Instancing.closest"}});
  builders[0]->setExternalUniformBuffers({"PROJECTION_UBO_TYPE"});
  auto caches = shader_mgr.createCacheVector(std::move(builders));
  ASSERT_TRUE(validate_shader_caches(caches));

  // Material
  auto material = resource_mgr.createMaterial(kTestName, caches, true);

  // Geometry
  auto sphere = build_uv_sphere(32, 32, true);
  auto [mesh_layout, mesh_vbo, mesh_ibo] =
      sphere->buildResources(resource_mgr,
                             "sphere",
                             BufferUsageBits::kDeviceAddressBit |
                                 BufferUsageBits::kAccelerationStructureReadOnlyBit |
                                 BufferUsageBits::kStorageBufferBit);

  // Bottom level acceleration structure
  auto accel_builder = resource_mgr.createAccelerationStructureBuilder();
  accel_builder->addTriangleData({*mesh_vbo,
                                  sphere->numVertices(),
                                  mesh_layout->getNumBytesPerItem(),
                                  *mesh_ibo,
                                  sphere->numIndices(),
                                  nullptr,  // transform buffer
                                  sphere->numTriangles()});
  auto blas =
      resource_mgr.createBottomLevelAccelerationStructure("Test BLAS", *accel_builder);

  //
  // Instances
  //

  // Add TLAS instance data to AccelerationStructure Builder
  // generate random distribution of spheres within a cube
  const uint32_t kNumInstances = 1000;
  const float kSphereScale = 0.1f;
  std::mt19937 pos_gen(1);
  std::mt19937 d_gen(2);
  std::uniform_real_distribution<float> pos_dis(-1.0f, 1.0f);

  for (uint32_t i = 0; i < kNumInstances; ++i) {
    AccelerationStructure::InstanceMatrixType m{1};
    m[0][3] = pos_dis(pos_gen);
    m[1][3] = pos_dis(pos_gen);
    m[2][3] = pos_dis(pos_gen);
    m[0][0] = kSphereScale;
    m[1][1] = kSphereScale;
    m[2][2] = kSphereScale;
    accel_builder->addInstanceData(m, blas->getDeviceAddress());
  }

  // Create a buffer to hold the instance data
  auto instances_buffer = resource_mgr.createBuffer(
      "instance data",
      {BufferType::kShaderStorageBuffer,
       accel_builder->getInstancesBufferSize(),
       BufferUsageBits::kTransferDestBit | BufferUsageBits::kDeviceAddressBit |
           BufferUsageBits::kAccelerationStructureReadOnlyBit});

  // Create the TLAS, filling the buffer with the accumulated instance data in
  // the builder
  auto tlas = resource_mgr.createTopLevelAccelerationStructure(
      "Test TLAS", *accel_builder, *instances_buffer);

  // Pipeline
  auto pipeline = resource_mgr.createRaytracingPipeline(kTestName, *material, {});
  pipeline->create(2);  // stack depth of 2 (raygen (primary or reflect) + shadow)

  // Shader binding table
  auto sbt = resource_mgr.createShaderBindingTable(*pipeline);

  // Camera
  Camera camera(Camera::Projection::kPerspective, Camera::Type::kLookAt);
  camera.setPerspectiveParams(
      60.0f, (float)render_width / (float)render_height, 0.1f, 512.0f);
  camera.setPosition({0.0f, 0.0f, 2.5f});
  camera.setTarget(glm::vec3{0.0f});

  auto projection_ubo = resource_mgr.createBuffer("Projection UBO",
                                                  {BufferType::kUniformBuffer,
                                                   Camera::getBufferDataSize(),
                                                   BufferUsageBits::kTransferDestBit,
                                                   BufferAccessType::kHostVisible});

  camera.updateBufferData(*projection_ubo);

  // Lights
  LightManager light_mgr;
  light_mgr.addParallelLight(
      glm::normalize(glm::vec3{0.5, -0.25, 0.5}), glm::vec3{1.5, 1.25, 1.0}, 1.0);
  light_mgr.addPointLight({-15, -35, 30}, {0.2, 0.2, 0.9}, 1.0, false);
  light_mgr.addPointLight({-5, 35, 5}, {0.8, 0.2, 0.0}, 2000.0, true);

  auto light_data_ssbo = light_mgr.createBuffer(resource_mgr);
  light_mgr.updateBufferData(*light_data_ssbo);
  light_mgr.bindToMaterial(*material, *light_data_ssbo);

  // Material properties
  PBRMaterialManager material_mgr;
  material_mgr.addCookTorranceMaterial(PBRMaterialDescriptor::ColorSource::kConstant,
                                       glm::vec4{0.6f, 0.8f, 0.4f, 1.0f},
                                       1.0f,
                                       0.2f,
                                       0.7f);
  auto material_data_ssbo = material_mgr.createBuffer(resource_mgr);
  material_mgr.updateBufferData(*material_data_ssbo);
  material_mgr.bindToMaterial(*material, *material_data_ssbo);

  material->setAccelerationStructureAttribute("topLevelAS", *tlas);
  material->setImageLoadStoreAttribute("outputImage", *output_texture);
  material->bindExternalUniformBufferToBlock("PROJECTION_UBO_TYPE", projection_ubo.get());
  material->bindShaderStorageBufferToBlock("Vertices", mesh_vbo.get());
  material->bindShaderStorageBufferToBlock("Indices", mesh_ibo.get());

  material->updateDescriptorSets();

  auto& cmd_list = device.getCommandList();
  cmd_list.traceRays(*pipeline, *sbt, render_width, render_height, 1).flush("trace");

  // Compare to golden image
  EXPECT_TRUE(
      this->golden_image_->compare(*output_texture, "rt_instancing_test", false, 10, 1));

  // Cleanup resources
  resource_mgr.destroyPipeline(std::move(pipeline));
  resource_mgr.destroyAccelerationStructure(std::move(blas));
  resource_mgr.destroyAccelerationStructure(std::move(tlas));
  resource_mgr.destroyBuffer(std::move(projection_ubo));
  resource_mgr.destroyBuffer(std::move(light_data_ssbo));
  resource_mgr.destroyBuffer(std::move(material_data_ssbo));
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
