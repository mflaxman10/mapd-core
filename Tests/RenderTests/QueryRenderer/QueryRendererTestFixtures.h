#pragma once

#include <gtest/gtest.h>

#include "CudaMgr/CudaMgr.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "Tests/RenderTests/GfxDriver/GfxDriverTestFixtures.h"

using namespace QueryRenderer;

namespace QueryRendererTests {

template <typename GTEST_BASE,
          typename DRIVER_TYPE,
          typename SHADER_LIBRARY,
          bool USE_CUDA = false>
class QueryRendererTestBase : public GTEST_BASE {
 protected:
  void SetUp() override {
    if constexpr (USE_CUDA) {
      cuda_mgr_ = std::make_unique<CudaMgr_Namespace::CudaMgr>(1);
      ASSERT_NE(nullptr, cuda_mgr_) << "Failed to create CudaMgr";
    }

    gfx_context_ =
        GfxDriverTests::GfxContextFactory<DRIVER_TYPE, SHADER_LIBRARY>::create();
    ASSERT_NE(nullptr, gfx_context_) << "Failed to create GfxContext";

    global_ctx_ = std::make_unique<GlobalRenderContext>(
        *gfx_context_, nullptr, cuda_mgr_.get(), 100000000, false, 4);
    ASSERT_NE(nullptr, global_ctx_) << "Failed to create GlobalRenderContext";

    global_ctx_->init(gfx_context_->getPrimaryDriver());
  }

  void TearDown() override {
    ASSERT_NO_THROW(global_ctx_ = nullptr)
        << "GlobalRenderContext destructor threw an exception";
    ASSERT_NO_THROW(gfx_context_ = nullptr) << "GfxContext destructor threw an exception";
    ASSERT_NO_THROW(cuda_mgr_ = nullptr) << "CudaMgr destructor threw an exception";
  }

  std::unique_ptr<CudaMgr_Namespace::CudaMgr> cuda_mgr_;
  std::unique_ptr<GfxContext> gfx_context_;
  std::unique_ptr<GlobalRenderContext> global_ctx_;
};

}  // namespace QueryRendererTests
