#include "Tests/RenderTests/GfxDriver/GfxDriverTestFixtures.h"

#include <memory>
#include <string>

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "Tests/RenderTests/Utils/AttachmentUtils.h"
#include "Tests/RenderTests/Utils/GoldenImage.h"
#include "Tests/RenderTests/Utils/ShaderUtils.h"
#include "Tests/TestHelpers.h"

namespace GfxDriverTests {

// Render dimensions for all tests (golden images 400x300)
// static constexpr uint32_t render_width = 400;
// static constexpr uint32_t render_height = 300;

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

TEST_F(RaytracingTest, DrawOneTriangle) {
  static constexpr std::string_view kTestName = "DrawOneTriangle";

  auto& device = *this->device_contexts_[0];

  // Skip test if device does not support raytracing
  if (!any_bits_set(device.getCapabilityBits() & DeviceCapabilityBits::kRaytracing)) {
    GTEST_SKIP() << "Device does not support raytracing";
  }

  // Generate shader spir-v
  auto const& shader_mgr = this->gfx_context_->getShaderManager();
  auto caches = shader_mgr.createCacheVectorFromTemplate(
      {{"RaytracingTest/DrawOneTriangle.raygen"},
       {"RaytracingTest/DrawOneTriangle.closest"},
       {"RaytracingTest/DrawOneTriangle.miss"}});
  ASSERT_TRUE(validate_shader_caches(caches));

  // Resources
  auto& resource_mgr = device.getResourceManager();

  // Material
  auto material = resource_mgr.createMaterial(kTestName, caches);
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
