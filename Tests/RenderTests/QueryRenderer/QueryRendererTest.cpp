#include "Tests/RenderTests/QueryRenderer/QueryRendererTestFixtures.h"

#include "GfxDriver/DriverInstance.h"
#include "GfxDriver/GfxContext.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "Tests/TestHelpers.h"

namespace QueryRendererTests {

using ::GfxDriverTests::DriverTypes;

// Render dimensions for all tests
static constexpr uint32_t render_width = 320;
static constexpr uint32_t render_height = 240;

#define USE_TYPED_TEST 1

#if USE_TYPED_TEST
template <typename DRIVER_TYPE>
using TypedQueryRendererTest = QueryRendererTestBase<::testing::Test, DRIVER_TYPE>;
TYPED_TEST_SUITE(TypedQueryRendererTest, DriverTypes);
#else
using QueryRendererTest = QueryRendererTestBase<::testing::Test, VulkanDriver>;
#endif

#if USE_TYPED_TEST
TYPED_TEST(TypedQueryRendererTest, CanInitRendererTest) {
#else
TEST_F(QueryRendererTest, CanInitRendererTest) {
#endif
  auto qrc = std::make_unique<QueryRendererContext>(nullptr, *this->global_ctx_);
  ASSERT_NE(nullptr, qrc);
  qrc->setWidthHeight(render_width, render_height);
  std::set<GpuId> used_gpus{0};
  this->global_ctx_->prepareRenderTargets(*qrc, used_gpus);
}

}  // namespace QueryRendererTests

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
