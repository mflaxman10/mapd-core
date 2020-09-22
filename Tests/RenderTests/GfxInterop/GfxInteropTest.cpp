#ifdef HAVE_CUDA
#include <cuda.h>
#endif  // HAVE_CUDA

#include "Tests/RenderTests/GfxDriver/GfxDriverTestFixtures.h"

#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/Resources/BufferLayout.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "GfxDriver/Resources/VertexBuffer.h"
#include "GfxInterop/InteropBufferFactory.h"
#include "GfxInterop/Utils/CudaErrorCheck.h"
#include "Tests/RenderTests/Utils/AttachmentUtils.h"
#include "Tests/RenderTests/Utils/ImageUtils.h"
#include "Tests/TestHelpers.h"

namespace GfxInteropTests {

enum class ImageOperation { kDoNothing, kWrite, kCompare };
static constexpr ImageOperation g_image_operation = ImageOperation::kCompare;

// Render dimensions for all tests (golden images 320x240)
static constexpr uint32_t render_width = 320;
static constexpr uint32_t render_height = 240;

// File paths
namespace {
static std::string g_golden_images_path(std::string(RENDER_TESTS_PATH) +
                                        "GfxInterop/golden_images/");
static std::string g_shaders_path(std::string(RENDER_TESTS_PATH) + "GfxInterop/shaders/");

void do_image_operation(Framebuffer& framebuffer,
                        const Framebuffer::Attachment attachment,
                        const std::string& filename_base) {
  if constexpr (g_image_operation == ImageOperation::kWrite) {
    write_png_image(
        framebuffer, attachment, g_golden_images_path + filename_base + ".png");
  } else if (g_image_operation == ImageOperation::kCompare) {
    compare_to_png_image(
        framebuffer, attachment, g_golden_images_path + filename_base + ".png");
  }
}
}  // namespace

//
// GfxInteropShaderLibrary
//
class GfxInteropShaderLibrary {
 public:
  static void init(Library& library) {
    library.addFromManifestFile("ShaderManifest.json", g_shaders_path);
  }
};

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

#define USE_TYPED_TEST 1

#if USE_TYPED_TEST
template <typename DRIVER_TYPE>
using TypedInteropTest =
    InteropTestBase<::testing::Test, DRIVER_TYPE, GfxInteropShaderLibrary>;
TYPED_TEST_SUITE(TypedInteropTest, GfxDriverTests::DriverTypes);
#else
using InteropTest =
    InteropTestBase<::testing::Test, GL::OpenGLDriver, GfxInteropShaderLibrary>;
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
                          resource_mgr,
                          buffer_type,
                          tracking_string,
                          buffer_size,
                          gfx::InteropType::kExternalProprietaryApi));
      EXPECT_EQ(mappable_buffer->getSourceBuffer().getNumBytes(), buffer_size);

      if (device->getVendor() == gfx::DeviceVendor::kNvidia) {
        EXPECT_EQ(mappable_buffer->getSourceBuffer().getAccessType(),
                  gfx::BufferAccessType::kExternalApi);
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

//
// Draw One Triangle
//
#if USE_TYPED_TEST
TYPED_TEST(TypedInteropTest, DrawOneInteropTriangle) {
#else
TEST_F(InteropTest, DrawOneInteropTriangle) {
#endif
  // Generate spirv
  auto caches = this->gfx_context_->getShaderManager().createCacheVectorFromTemplate(
      {{"RenderTests/drawOneInteropTriangleTest.vert"},
       {"RenderTests/drawOneInteropTriangleTest.frag"}});
  ASSERT_NE(caches.size(), size_t{0});
  ASSERT_NE(caches[0]->getSpirv().size(), size_t{0});
  ASSERT_NE(caches[1]->getSpirv().size(), size_t{0});

  for (auto& device : this->device_contexts_) {
    // begin_renderdoc_vulkan_capture();
    DeviceContext::ContextGuard ctx_guard(device.get(), false);

    auto& resource_mgr = device->getResourceManager();

    // material
    auto material = resource_mgr.createMaterial("Test", caches);
    ASSERT_NE(material, nullptr);

    // attachment manager and textures
    auto [attachment_mgr, textures] =
        build_attachments(resource_mgr,
                          render_width,
                          render_height,
                          {{PixelFormat::kRGBA8, Framebuffer::Attachment::kColor0}});

    // renderpass and framebuffer
    auto render_pass = resource_mgr.createRenderPass("Test",
                                                     attachment_mgr,
                                                     true,
                                                     ImageLayout::kUndefined,
                                                     ImageLayout::kAttachment,
                                                     {});
    ASSERT_NE(render_pass, nullptr);
    auto framebuffer = resource_mgr.createFramebuffer(
        "Test", *render_pass, attachment_mgr, render_width, render_height, 1u);
    ASSERT_NE(framebuffer, nullptr);

    // vertex buffer, layout, and attr map
    auto buffer_layout = std::make_shared<InterleavedBufferLayout>();
    ASSERT_NE(buffer_layout, nullptr);
    buffer_layout->addAttribute("in_position", BufferAttrType::kVec2f);
    buffer_layout->addAttribute("in_color", BufferAttrType::kVec3f);

    // clang-format off
    std::array<float, 15> vertex_data{-0.5f,  0.5f,  1.0f, 0.0f, 0.0f,
                                      0.0f, -0.5f,  0.0f, 1.0f, 0.0f,
                                      0.5f,  0.5f,  0.0f, 0.0f, 1.0f};
    // clang-format on
    auto const vbo_size = vertex_data.size() * sizeof(float);

    auto interop_vbo = gfx::InteropBufferFactory::createInteropMappableBuffer(
        resource_mgr,
        gfx::BufferType::kVertexBuffer,
        "interop vbo",
        vbo_size,
        gfx::InteropType::kExternalProprietaryApi);
    ASSERT_NE(interop_vbo, nullptr);

    this->setExternalApiContext(*device);
    auto mapped_vbo = gfx::InteropBufferFactory::mapBuffer(interop_vbo);
    EXPECT_EQ(interop_vbo, nullptr);
    EXPECT_EQ(mapped_vbo->descriptor.num_bytes, vbo_size);

    switch (device->getVendor()) {
      case gfx::DeviceVendor::kNvidia: {
#ifdef HAVE_CUDA
        ASSERT_EQ(
            cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(mapped_vbo->descriptor.handle),
                         vertex_data.data(),
                         vbo_size),
            CUDA_SUCCESS);
#else
        LOG(FATAL) << "Not supported yet.";
#endif  // HAVE_CUDA
      } break;
      case gfx::DeviceVendor::kAMD:
      case gfx::DeviceVendor::kIntel:
      case gfx::DeviceVendor::kOther:
        LOG(FATAL) << "Not supported yet.";
    }
    interop_vbo = gfx::InteropBufferFactory::unmapBuffer(mapped_vbo);
    EXPECT_EQ(mapped_vbo, nullptr);
    EXPECT_NE(interop_vbo, nullptr);

    auto* vertex_buffer = static_cast<VertexBuffer*>(&(interop_vbo->getSourceBuffer()));
    vertex_buffer->getLayoutManager().replaceBufferLayoutAtOffset(
        buffer_layout, vbo_size, 0);

    VboLayoutAttrToShaderAttrMap attr_map;
    auto pair = std::make_pair(vertex_buffer, buffer_layout);
    auto attr_list =
        VboAttrToShaderAttrList{{"in_position", "in_position"}, {"in_color", "in_color"}};
    attr_map.insert({pair, attr_list});

    // pipeline
    auto primitive_assembly = resource_mgr.createPrimitiveAssembly(
        "Test", PrimitiveTopology::kTriangleList, *material, attr_map);
    PipelineDescriptor pipeline_desc;
    auto pipeline = resource_mgr.createPipeline(
        "Test", &pipeline_desc, material.get(), primitive_assembly.get());

    pipeline->create(*render_pass);

    // render via command list
    device->getCommandExecutor().setRenderArea(0, 0, render_width, render_height);
    auto& cmd_list = device->getCommandList();
    cmd_list.beginRenderPass(*render_pass, *framebuffer, true)
        .drawVertices(*pipeline, *vertex_buffer, 3)
        .endRenderPass()
        .flush();

    // Image operation (golden-image compare)
    do_image_operation(
        *framebuffer, Framebuffer::Attachment::kColor0, "draw_one_interop_triangle_test");

    // destroy resources
    resource_mgr.destroyPipeline(std::move(pipeline));
    material = nullptr;
    InteropBufferFactory::destroyInteropMappableBuffer(resource_mgr,
                                                       std::move(interop_vbo));
    resource_mgr.destroyFramebuffer(std::move(framebuffer));
    for (auto& texture : textures) {
      resource_mgr.destroyTexture2d(std::move(texture));
    }
    resource_mgr.destroyRenderPass(std::move(render_pass));
    // end_renderdoc_vulkan_capture();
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
