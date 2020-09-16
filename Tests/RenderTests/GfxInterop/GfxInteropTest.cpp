#ifdef HAVE_CUDA
#include <cuda.h>
#endif  // HAVE_CUDA

#include "Tests/RenderTests/GfxDriver/GfxDriverTestFixtures.h"

#include "GfxInterop/InteropBufferFactory.h"
#include "GfxInterop/Utils/CudaErrorCheck.h"
#include "Tests/TestHelpers.h"

namespace GfxInteropTests {

template <typename GTEST_BASE, typename DRIVER_TYPE, typename SHADER_LIBRARY>
class InteropTestBase
    : public GfxDriverTests::DeviceContextTest<GTEST_BASE, DRIVER_TYPE, SHADER_LIBRARY> {
  using Base = GfxDriverTests::DeviceContextTest<GTEST_BASE, DRIVER_TYPE, SHADER_LIBRARY>;

 protected:
  void SetUp() override {
    Base::SetUp();

#ifdef HAVE_CUDA
    ASSERT_EQ(cuInit(0), CUDA_SUCCESS);
    int device_count;
    ASSERT_EQ(cuDeviceGetCount(&device_count), CUDA_SUCCESS);
    std::map<omnisci::UUID, CUdevice> cuda_devices;
    for (int i = 0; i < device_count; ++i) {
      CUdevice cuda_device;
      ASSERT_EQ(cuDeviceGet(&cuda_device, i), CUDA_SUCCESS) << i;

      CUuuid cuda_uuid;
      ASSERT_EQ(cuDeviceGetUuid(&cuda_uuid, cuda_device), CUDA_SUCCESS) << i;

      ASSERT_EQ(
          cuda_devices.try_emplace(omnisci::UUID(cuda_uuid.bytes), cuda_device).second,
          true)
          << i;
    }

    for (auto& device_ctx : this->device_contexts_) {
      auto itr = cuda_devices.find(device_ctx->getGpuUUID());
      if (itr != cuda_devices.end()) {
        ASSERT_EQ(device_ctx->getVendor(), gfx::DeviceVendor::kNvidia)
            << device_ctx->getGpuUUID() << ", " << device_ctx->getGpuId();

        CUcontext cuda_ctx;
        ASSERT_EQ(cuCtxCreate(&cuda_ctx, 0, itr->second), CUDA_SUCCESS);
        ASSERT_NE(nullptr, cuda_ctx);

        ASSERT_EQ(cuda_contexts_.try_emplace(itr->first, cuda_ctx).second, true)
            << device_ctx->getGpuUUID() << ", " << device_ctx->getGpuId();

      } else {
        ASSERT_NE(device_ctx->getVendor(), gfx::DeviceVendor::kNvidia)
            << device_ctx->getGpuUUID() << ", " << device_ctx->getGpuId();
      }
    }
#endif  // HAVE_CUDA
  }

  void TearDown() override {
#ifdef HAVE_CUDA
    for (auto& [uuid, cuda_ctx] : cuda_contexts_) {
      ASSERT_EQ(cuCtxDestroy(cuda_ctx), CUDA_SUCCESS) << uuid;
    }
    cuda_contexts_.clear();
#endif  // HAVE_CUDA

    Base::TearDown();
  }

  void setExternalApiContext(const gfx::DeviceContext& device_ctx) {
#ifdef HAVE_CUDA
    auto itr = cuda_contexts_.find(device_ctx.getGpuUUID());
    if (itr != cuda_contexts_.end()) {
      ASSERT_EQ(cuCtxSetCurrent(itr->second), CUDA_SUCCESS) << itr->first;
    }
#endif  // HAVE_CUDA
  }

#ifdef HAVE_CUDA
  std::map<omnisci::UUID, CUcontext> cuda_contexts_;
#endif  // HAVE_CUDA
};

#define USE_TYPED_TEST 0

#if USE_TYPED_TEST
template <typename DRIVER_TYPE>
using TypedInteropTest =
    InteropTestBase<::testing::Test, DRIVER_TYPE, GfxDriverTests::EmptyShaderLibrary>;
TYPED_TEST_SUITE(TypedInteropTest, GfxDriverTests::DriverTypes);
#else
using InteropTest = InteropTestBase<::testing::Test,
                                    GL::OpenGLDriver,
                                    GfxDriverTests::EmptyShaderLibrary>;
#endif

#if USE_TYPED_TEST
TYPED_TEST(TypedInteropTest, InteropBufferFactoryTest) {
#else
TEST_F(InteropTest, InteropBufferFactoryTest) {
#endif
  constexpr uint64_t buffer_size = 1024;
  static constexpr std::array<BufferType, 6> generic_buffer_types = {
      BufferType::kVertexBuffer,
      BufferType::kUniformBuffer,
      BufferType::kIndirectDrawVertexBuffer,
      BufferType::kIndirectDrawIndexBuffer,
      BufferType::kShaderStorageBuffer};

  for (auto& device : this->device_contexts_) {
    DeviceContext::ContextGuard ctx_guard(device.get(), false);
    auto& resource_mgr = device->getResourceManager();

    for (auto buffer_type : generic_buffer_types) {
      std::unique_ptr<InteropMappableBuffer> mappable_buffer;

      // Tests the convert API
      std::string tracking_string("InteropBufferFactoryTest" + to_string(buffer_type));
      EXPECT_NO_THROW(mappable_buffer = InteropBufferFactory::createInteropMappableBuffer(
                          resource_mgr, buffer_type, tracking_string, buffer_size));
      EXPECT_EQ(mappable_buffer->getSourceBuffer().getNumBytes(), buffer_size);

      if (device->getVendor() == gfx::DeviceVendor::kNvidia) {
        EXPECT_EQ(mappable_buffer->getSourceBuffer().getAccessType(),
                  gfx::BufferAccessType::kDeviceLocal);
        EXPECT_EQ(mappable_buffer->getSourceBuffer().getAccessFreq(),
                  gfx::BufferAccessFreq::kDynamic);
      }

      // grab the pointer of the source buffer for a subsequent test
      auto const* source_buffer_ptr = &(mappable_buffer->getSourceBuffer());

      this->setExternalApiContext(*device);

      std::unique_ptr<InteropMappedBuffer> mapped_buffer;
      EXPECT_NO_THROW(mapped_buffer = InteropBufferFactory::mapBuffer(mappable_buffer));
      ASSERT_EQ(nullptr, mappable_buffer);
      ASSERT_NE(nullptr, mapped_buffer);
      EXPECT_NE(nullptr, mapped_buffer->descriptor.handle);
      EXPECT_EQ(mapped_buffer->descriptor.num_bytes, buffer_size);
      EXPECT_EQ(&(mapped_buffer->getSourceBuffer()), source_buffer_ptr);

      EXPECT_NO_THROW(mappable_buffer = InteropBufferFactory::unmapBuffer(mapped_buffer));
      EXPECT_EQ(nullptr, mapped_buffer);
      EXPECT_NE(nullptr, mappable_buffer);
      EXPECT_EQ(&(mappable_buffer->getSourceBuffer()), source_buffer_ptr);

      EXPECT_NO_THROW(InteropBufferFactory::destroyInteropMappableBuffer(
          resource_mgr, std::move(mappable_buffer)));
    }
  }
}

}  // namespace GfxInteropTests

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
#else
  LOG(WARNING) << "GfxInterop test only support CUDA builds currently";
#endif

  return err;
}
