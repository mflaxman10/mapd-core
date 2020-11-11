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
    std::map<omnisci::UUID, DeviceContext*> uuid_to_device_ctx_map;
    for (auto& device_ctx : this->device_contexts_) {
      if (device_ctx->getVendor() == gfx::DeviceVendor::kNvidia) {
        ASSERT_EQ(
            uuid_to_device_ctx_map.try_emplace(device_ctx->getGpuUUID(), device_ctx.get())
                .second,
            true);
      }
    }

    ASSERT_EQ(cuInit(0), CUDA_SUCCESS);
    int device_count;
    ASSERT_EQ(cuDeviceGetCount(&device_count), CUDA_SUCCESS);
    for (int i = 0; i < device_count; ++i) {
      CUdevice cuda_device;
      ASSERT_EQ(cuDeviceGet(&cuda_device, i), CUDA_SUCCESS) << i;

      CUuuid cuda_uuid;
      ASSERT_EQ(cuDeviceGetUuid(&cuda_uuid, cuda_device), CUDA_SUCCESS) << i;

      auto itr = uuid_to_device_ctx_map.find(omnisci::UUID(cuda_uuid.bytes));
      if (itr != uuid_to_device_ctx_map.end()) {
        auto const* device_ctx = itr->second;
        ASSERT_EQ(device_ctx->getVendor(), gfx::DeviceVendor::kNvidia)
            << device_ctx->getGpuUUID() << ", " << device_ctx->getGpuId() << ", " << i;

        CUcontext cuda_ctx;
        ASSERT_EQ(cuCtxCreate(&cuda_ctx, 0, cuda_device), CUDA_SUCCESS);
        ASSERT_NE(nullptr, cuda_ctx);

        ASSERT_EQ(cuda_contexts_.try_emplace(itr->first, cuda_ctx).second, true)
            << device_ctx->getGpuUUID() << ", " << device_ctx->getGpuId() << ", " << i;

        uuid_to_device_ctx_map.erase(itr);
      }
    }

    // clear out nvidia device contexts that may have been hidden, i.e. via
    // CUDA_VISIBLE_DEVICES, but keep non-nvidia device contexts.
    this->device_contexts_.erase(
        std::remove_if(this->device_contexts_.begin(),
                       this->device_contexts_.end(),
                       [&uuid_to_device_ctx_map](auto const& device_context) {
                         return uuid_to_device_ctx_map.find(
                                    device_context->getGpuUUID()) !=
                                uuid_to_device_ctx_map.end();
                       }),
        this->device_contexts_.end());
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

struct InteropBufferFactoryTestExecutor {
  static constexpr uint64_t buffer_size = 1024;
  static constexpr std::array<BufferType, 6> generic_buffer_types = {
      BufferType::kVertexBuffer,
      BufferType::kIndirectDrawVertexBuffer,
      BufferType::kIndirectDrawIndexBuffer,
      BufferType::kUniformBuffer,
      BufferType::kShaderStorageBuffer};

  using PostMappableBufferCreateCallback =
      std::function<void(const gfx::DeviceContext&, const gfx::InteropMappableBuffer&)>;

  static void executeTest(DeviceContextVector& device_contexts,
                          const gfx::InteropType interop_type,
                          PostMappableBufferCreateCallback post_buffer_create_callback) {
    for (auto& device : device_contexts) {
      DeviceContext::ContextGuard ctx_guard(device.get(), false);
      auto& resource_mgr = device->getResourceManager();

      for (auto buffer_type : generic_buffer_types) {
        std::unique_ptr<InteropMappableBuffer> mappable_buffer;

        // Tests the convert API
        std::string tracking_string("InteropBufferFactoryTest " + to_string(buffer_type) +
                                    " " + std::to_string(static_cast<int>(interop_type)));
        EXPECT_NO_THROW(
            mappable_buffer = InteropBufferFactory::createInteropMappableBuffer(
                resource_mgr, tracking_string, {interop_type, buffer_type, buffer_size}));
        EXPECT_EQ(mappable_buffer->getSourceBuffer().getNumBytes(), buffer_size);
        if (post_buffer_create_callback) {
          post_buffer_create_callback(*device, *mappable_buffer);
        }

        // grab the pointer of the source buffer for a subsequent test
        auto const* source_buffer_ptr = &(mappable_buffer->getSourceBuffer());

        std::unique_ptr<InteropMappedBuffer> mapped_buffer;
        EXPECT_NO_THROW(mapped_buffer = InteropBufferFactory::mapBuffer(mappable_buffer));
        ASSERT_EQ(nullptr, mappable_buffer);
        ASSERT_NE(nullptr, mapped_buffer);
        EXPECT_NE(nullptr, mapped_buffer->descriptor.handle);
        EXPECT_EQ(mapped_buffer->descriptor.num_bytes, buffer_size);
        EXPECT_EQ(&(mapped_buffer->getSourceBuffer()), source_buffer_ptr);

        EXPECT_NO_THROW(mappable_buffer =
                            InteropBufferFactory::unmapBuffer(mapped_buffer));
        EXPECT_EQ(nullptr, mapped_buffer);
        EXPECT_NE(nullptr, mappable_buffer);
        EXPECT_EQ(&(mappable_buffer->getSourceBuffer()), source_buffer_ptr);

        EXPECT_NO_THROW(InteropBufferFactory::destroyInteropMappableBuffer(
            resource_mgr, std::move(mappable_buffer)));
      }
    }
  }
};

#if USE_TYPED_TEST
TYPED_TEST(TypedInteropTest, InteropBufferFactoryHostDeviceTest) {
#else
TEST_F(InteropTest, InteropBufferFactoryHostDeviceTest) {
#endif

  InteropBufferFactoryTestExecutor::executeTest(
      this->device_contexts_,
      InteropType::kHostDevice,
      [](auto const& device_context, auto const& mappable_buffer) {
        if (device_context.getDriverType() == gfx::DriverType::kVulkan) {
          // check that it's staged, i.e. source buffer is device local
          // TODO(croot): add an enum for the underlying interop mapper type
          EXPECT_EQ(mappable_buffer.getSourceBuffer().getAccessType(),
                    gfx::BufferAccessType::kDeviceLocal);
          EXPECT_EQ(mappable_buffer.getSourceBuffer().getAccessFreq(),
                    gfx::BufferAccessFreq::kDynamic);
        } else {
          // check that it's unstaged, i.e. source buffer is kHostVisible
          EXPECT_EQ(mappable_buffer.getSourceBuffer().getAccessType(),
                    gfx::BufferAccessType::kHostVisible);
          EXPECT_EQ(mappable_buffer.getSourceBuffer().getAccessFreq(),
                    gfx::BufferAccessFreq::kDynamic);
        }
      });
}

#ifdef HAVE_CUDA
// cuda is the only currently supported external api
#if USE_TYPED_TEST
TYPED_TEST(TypedInteropTest, InteropBufferFactoryExternalApiTest) {
#else
TEST_F(InteropTest, InteropBufferFactoryExternalApiTest) {
#endif

  InteropBufferFactoryTestExecutor::executeTest(
      this->device_contexts_,
      InteropType::kExternalProprietaryApi,
      [this](auto const& device_context, auto const& mappable_buffer) {
        if (device_context.getVendor() == gfx::DeviceVendor::kNvidia) {
          EXPECT_EQ(mappable_buffer.getSourceBuffer().getAccessType(),
                    gfx::BufferAccessType::kExternalApi);
          EXPECT_EQ(mappable_buffer.getSourceBuffer().getAccessFreq(),
                    gfx::BufferAccessFreq::kDynamic);
        }
        this->setExternalApiContext(device_context);
      });
}

#endif  // HAVE_CUDA

//
// Draw One Triangle
//
struct DrawOneInteropTriangleExecutor {
  using PostMappableBufferCreateCallback =
      std::function<void(const gfx::DeviceContext&, const gfx::InteropMappableBuffer&)>;

  using PostMapCallback = std::function<void(const gfx::DeviceContext&,
                                             const gfx::InteropMappedBuffer&,
                                             const void*,       // the vbo data
                                             const uint64_t)>;  // the vbo data size

  static void executeTest(gfx::GfxContext& gfx_context,
                          DeviceContextVector& device_contexts,
                          const gfx::InteropType interop_type,
                          PostMappableBufferCreateCallback post_create_callback,
                          PostMapCallback post_map_callback) {
    // Generate spirv
    auto caches = gfx_context.getShaderManager().createCacheVectorFromTemplate(
        {{"RenderTests/drawOneInteropTriangleTest.vert"},
         {"RenderTests/drawOneInteropTriangleTest.frag"}});
    ASSERT_NE(caches.size(), size_t{0});
    ASSERT_NE(caches[0]->getSpirv().size(), size_t{0});
    ASSERT_NE(caches[1]->getSpirv().size(), size_t{0});

    for (auto& device : device_contexts) {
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
          "interop vbo",
          {interop_type, gfx::BufferType::kVertexBuffer, vbo_size});
      ASSERT_NE(interop_vbo, nullptr);
      if (post_create_callback) {
        post_create_callback(*device, *interop_vbo);
      }

      auto mapped_vbo = gfx::InteropBufferFactory::mapBuffer(interop_vbo);
      EXPECT_EQ(interop_vbo, nullptr);
      EXPECT_EQ(mapped_vbo->descriptor.num_bytes, vbo_size);

      if (post_map_callback) {
        post_map_callback(*device, *mapped_vbo, vertex_data.data(), vbo_size);
      }

      interop_vbo = gfx::InteropBufferFactory::unmapBuffer(mapped_vbo);
      EXPECT_EQ(mapped_vbo, nullptr);
      EXPECT_NE(interop_vbo, nullptr);

      auto* vertex_buffer = static_cast<VertexBuffer*>(&(interop_vbo->getSourceBuffer()));
      vertex_buffer->getLayoutManager().replaceBufferLayoutAtOffset(
          buffer_layout, vbo_size, 0);

      VboLayoutAttrToShaderAttrMap attr_map;
      auto pair = std::make_pair(vertex_buffer, buffer_layout);
      auto attr_list = VboAttrToShaderAttrList{{"in_position", "in_position"},
                                               {"in_color", "in_color"}};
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
      do_image_operation(*framebuffer,
                         Framebuffer::Attachment::kColor0,
                         "draw_one_interop_triangle_test");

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
};

#if USE_TYPED_TEST
TYPED_TEST(TypedInteropTest, DrawOneHostDeviceInteropTriangle) {
#else
TEST_F(InteropTest, DrawOneHostDeviceInteropTriangle) {
#endif
  DrawOneInteropTriangleExecutor::executeTest(
      *this->gfx_context_,
      this->device_contexts_,
      gfx::InteropType::kHostDevice,
      nullptr,
      [](auto const& device,
         auto const& mapped_buffer,
         auto* data,
         auto const num_bytes) {
        std::memcpy(mapped_buffer.descriptor.handle, data, num_bytes);
      });
}

#ifdef HAVE_CUDA
// cuda is currently the only supported external api
#if USE_TYPED_TEST
TYPED_TEST(TypedInteropTest, DrawOneExternalApiInteropTriangle) {
#else
TEST_F(InteropTest, DrawOneExternalApiInteropTriangle) {
#endif
  DrawOneInteropTriangleExecutor::executeTest(
      *this->gfx_context_,
      this->device_contexts_,
      gfx::InteropType::kExternalProprietaryApi,
      [this](auto const& device, auto const& mappable_buffer) {
        this->setExternalApiContext(device);
      },
      [](auto const& device,
         auto const& mapped_buffer,
         auto* data,
         auto const num_bytes) {
        switch (device.getVendor()) {
          case gfx::DeviceVendor::kNvidia: {
#ifdef HAVE_CUDA
            ASSERT_EQ(cuMemcpyHtoD(
                          reinterpret_cast<CUdeviceptr>(mapped_buffer.descriptor.handle),
                          data,
                          num_bytes),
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
      });
}
#endif  // HAVE_CUDA

}  // namespace GfxInteropTests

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
