#include "Tests/RenderTests/GfxDriver/GfxDriverTestFixtures.h"

#include <memory>
#include <set>

#ifdef HAVE_VULKAN
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#endif
#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Pipeline/Material.h"
#include "Shared/Logger.h"
#include "Tests/TestHelpers.h"

using namespace GfxDriver::GL;

namespace GfxDriverTests {

/*
 * Driver creation tests
 *
 * These are non-fixture based tests that will ideally run first (after death tests which
 * gtest always runs first). Failures in these tests indicate a fundamental break in the
 * ability to initialize the platform code.
 *
 * NOTE: Typically private API is not tested, however given the significant amount
 * of private code in the platform layer we MAY want to implement some platform
 * tests.
 */

TEST(GfxDriverTest, CanCreateOpenGLDriver) {
  auto driver = std::make_unique<DriverInstance>(DriverType::kOpenGL);
}

#ifdef HAVE_VULKAN
TEST(GfxDriverTest, CanCreateVulkanDriver) {
  auto driver = std::make_unique<DriverInstance>(DriverType::kVulkan);
}
#endif

TEST(GfxDriverTest, TestInvalidDriverType) {
  DriverInstanceUqPtr driver;
  EXPECT_ANY_THROW(driver =
                       std::make_unique<DriverInstance>(static_cast<DriverType>(255)));
}

/*
 * DeviceContext creation tests
 *
 * Uses the GfxDriver test fixture to exercise the DeviceContext creation APIs
 * using fresh driver instances for each test. These are typed tests so all driver
 * types will be tested.
 */
TYPED_TEST(TypedDriverTest, CanCreateDeviceContexts) {
  auto uuids = this->driver_->getUUIDs();
  ASSERT_NE(0UL, uuids.size())
      << "No UUIDs return from getUUIDs(), no valid Vulkan devices?";

  auto device_contexts = this->createDeviceContexts(uuids, this->mock_cuda_ids_);

  // Check size
  ASSERT_EQ(device_contexts.size(), uuids.size());

  // loop and destroy (easier for debugging than just clearing the vector or letting it
  // go out of scope)
  for (auto& device_context : device_contexts) {
    device_context = nullptr;
  }
}

TYPED_TEST(TypedDriverTest, CanRecreateDriverAndContexts) {
  auto uuids = this->driver_->getUUIDs();
  ASSERT_NE(0UL, uuids.size())
      << "No UUIDs return from getUUIDs(), no valid Vulkan devices?";

  auto device_contexts = this->createDeviceContexts(uuids, this->mock_cuda_ids_);
  ASSERT_EQ(device_contexts.size(), uuids.size());
  this->destroyDeviceContexts(device_contexts);

  // destroy and recreate the driver instance
  this->TearDown();
  this->SetUp();

  device_contexts = this->createDeviceContexts(uuids, this->mock_cuda_ids_);
  ASSERT_EQ(device_contexts.size(), uuids.size());
  this->destroyDeviceContexts(device_contexts);
}

// DeviceContext creation failure test (bad UUID)
TYPED_TEST(TypedDriverTest, DeviceContextCreationBadUUIDTest) {
  EXPECT_ANY_THROW((void)this->driver_->createDeviceContext(
      omnisci::empty_uuid, 0, *this->shader_mgr_));
}

/*
 * DeviceContext API tests
 *
 * Uses the DeviceContext test fixture to exercise the DeviceContext API using fresh
 * DeviceContexts for each registered test.
 * These are typed tests so all driver types will be tested.
 */
TYPED_TEST(TypedDeviceContextTest, GetDeviceProperties) {
  std::set<DeviceId> device_ids;
  for (size_t i = 0; i < this->device_contexts_.size(); ++i) {
    EXPECT_EQ(this->device_contexts_[i]->getGpuUUID(), this->uuids_[i]);
    EXPECT_TRUE(this->device_contexts_[i]->getLimits().areValid());
    // Vulkan driver relies on cuda id being set externally
#ifdef HAVE_VULKAN
    if constexpr (std::is_same_v<TypeParam, VulkanDriver>) {
      EXPECT_EQ(this->device_contexts_[i]->getGpuId(), this->mock_cuda_ids_[i]);
    }
#endif

// OpenGL driver (Egl) queries cuda id via an EGL extension. The best we
// can do here without pulling Cuda into the test is to check all devices
// have a unique id. Only do this if cuda is enabled.
// TODO(scb): EglPlatform should assign passed in DeviceIds if Cuda
// is disabled.
#ifdef HAVE_CUDA
    EXPECT_TRUE(device_ids.insert(this->device_contexts_[i]->getGpuId()).second);
#endif
  }
}

/*
 * Vulkan DeviceContext specific tests
 */
#ifdef HAVE_VULKAN
TEST_F(VulkanDeviceContextTest, GetVulkanDeviceContextProperties) {
  for (auto& dc : this->device_contexts_) {
    auto* vulkan_dc = dynamic_cast<VulkanDeviceContext*>(dc.get());
    ASSERT_NE(vulkan_dc, nullptr);
    // TODO: figure out how test against VK_NULL_HANDLE
    EXPECT_NE(vulkan_dc->getHandle(), nullptr);
    EXPECT_NE(vulkan_dc->getPhysicalDeviceHandle(), nullptr);
  }
}
#endif

/*
 * OpenGLContext specific tests
 */
static std::vector<gl::GLenum> gl_enable_flag_enum_values({gl::GL_BLEND,
                                                           gl::GL_CULL_FACE,
                                                           gl::GL_MULTISAMPLE,
                                                           gl::GL_DEPTH_TEST,
                                                           gl::GL_STENCIL_TEST,
                                                           gl::GL_PROGRAM_POINT_SIZE});

TEST_F(OpenGLContextTest, OpenGLContextGLEnableTest) {
  // Just grab context(0) in case of multi-gpu
  auto* glcontext = dynamic_cast<OpenGLContext*>(this->device_contexts_[0].get());
  ASSERT_NE(glcontext, nullptr);

  DeviceContext::ContextGuard ctx_guard(glcontext);

  // Test invalid enum
  // This kills the test instance but shouldn't. This either needs to be fixed or
  // converted to a death test
  // EXPECT_ANY_THROW(glcontext->setEnabled(gl::GL_BYTE, true));

  // Test values actually stick
  for (auto gl_enum : gl_enable_flag_enum_values) {
    EXPECT_NO_THROW(glcontext->setEnabled(gl_enum, true));
    bool value;
    EXPECT_NO_THROW(value = glcontext->getAttr<bool>(gl_enum));
    EXPECT_EQ(true, value);
    EXPECT_NO_THROW(glcontext->setEnabled(gl_enum, false));
    EXPECT_NO_THROW(value = glcontext->getAttr<bool>(gl_enum));
    EXPECT_EQ(false, value);
  }
}

/*
 * ResourceManager tests
 *
 * Currently OpenGL only as the VulkanResourceMgr is largely a stub implementation
 * This is just to ensure it works.
 */
TEST_F(OpenGLContextTest, CanCreateVertexBuffer) {
  constexpr size_t buffer_size = 1024;
  for (auto& device : this->device_contexts_) {
    DeviceContext::ContextGuard ctx_guard(device.get(), false);
    auto& resource_mgr = device->getResourceManager();
    BufferWrapper* vertex_buffer{};
    EXPECT_NO_THROW(vertex_buffer = resource_mgr.createBuffer(BufferType::kVertexBuffer,
                                                              "TestCanCreateVertexBuffer",
                                                              buffer_size));
    EXPECT_NE(nullptr, vertex_buffer);
    auto const& tracking_data = vertex_buffer->getTrackingData();
    EXPECT_EQ(tracking_data.origin, "TestCanCreateVertexBuffer");
    EXPECT_NO_THROW(resource_mgr.destroyBuffer(vertex_buffer));
    // EXPECT_EQ(nullptr, vertex_buffer); // TODO(scb): nullification via resource_ptr
    // wrapper
  }
}

/*
 * Parameterized tests
 */
using GLBufferCreateWithSizeTest = OpenGLContextTestWithParam<size_t>;

// Test to run per-parameter in the suite
TEST_P(GLBufferCreateWithSizeTest, WithSize) {
  auto const& buffer_size = GetParam();
  for (auto& device : this->device_contexts_) {
    DeviceContext::ContextGuard ctx_guard(device.get(), false);
    auto& resource_mgr = device->getResourceManager();
    BufferWrapper* vertex_buffer{};
    EXPECT_NO_THROW(vertex_buffer = resource_mgr.createBuffer(BufferType::kVertexBuffer,
                                                              "CreateSizedBufferTests",
                                                              buffer_size));
    EXPECT_NE(nullptr, vertex_buffer);
    auto const& tracking_data = vertex_buffer->getTrackingData();
    EXPECT_EQ(tracking_data.origin, std::string("CreateSizedBufferTests"));
    EXPECT_NO_THROW(resource_mgr.destroyBuffer(vertex_buffer));
    // EXPECT_EQ(nullptr, vertex_buffer); // TODO(scb): nullification via resource_ptr
    // wrapper
  }
}

// Instantiate the tests
INSTANTIATE_TEST_SUITE_P(CreateBuffers,
                         GLBufferCreateWithSizeTest,
                         ::testing::Values(32, 128, 512, 1024));

/*
 * GLShader
 */
using GLShaderTest =
    DeviceContextTest<::testing::Test, GL::OpenGLDriver, QueryRendererShaderLibrary>;
TEST_F(GLShaderTest, CanCreateGLShaderWithBuilders) {
  auto builders = this->shader_mgr_->createBuilderVector(
      {{"Rendering/SMAAPassThru.vert"}, {"Rendering/SMAASeparateMultiSample.frag"}});
  for (auto& device : this->device_contexts_) {
    DeviceContext::ContextGuard ctx_guard(device.get(), false);
    EXPECT_TRUE(device->getLimits().areValid());
    auto& resource_mgr = device->getResourceManager();
    Shader* shader = nullptr;
    EXPECT_NO_THROW(shader = resource_mgr.createShader("Test Shader", builders));
    EXPECT_NE(shader, nullptr);
  }
}

/*
 * Death tests
 */
#ifndef NDEBUG
// The EglPlatform trap for this case is only enabled in debug builds
TEST_F(OpenGLContextDeathTest, CheckActiveGLContextDeathTest) {
  // Just grab context(0) in case of multi-gpu
  auto* glcontext = dynamic_cast<OpenGLContext*>(this->device_contexts_[0].get());
  ASSERT_NE(glcontext, nullptr);
  // Attempting to call an OpenGL function with no active context
  EXPECT_DEATH(glcontext->setEnabled(gl::GL_BLEND, true), "");
}
#endif

}  // namespace GfxDriverTests

int main(int argc, char* argv[]) {
  TestHelpers::init_logger_stderr_only(argc, argv);
  ::testing::InitGoogleTest(&argc, argv);

  int err{0};
#ifdef HAVE_CUDA
  try {
    testing::FLAGS_gtest_death_test_style = "threadsafe";
    err = RUN_ALL_TESTS();
  } catch (const std::exception& e) {
    LOG(ERROR) << e.what();
  }
#endif

  return err;
}
