#include "Tests/RenderTests/GfxDriver/GfxDriverTestFixtures.h"

#include <memory>
#include <set>

#ifdef HAVE_VULKAN
#include "GfxDriver/Drivers/Vulkan/Commands/StagingContext.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanHostVisibleBufferWrapper.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanResourceManager.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanTexture2d.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanMemoryMgr.h"
#endif
#include "GfxDriver/Commands/CommandExecutor.h"
#include "GfxDriver/Commands/CommandList.h"
#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/GfxContext.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/Resources/AttachmentManager.h"
#include "GfxDriver/Resources/HostVisibleBufferWrapper.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "GfxDriver/Resources/SinkedPtr.h"
#include "Logger/Logger.h"
#include "Shared/scope.h"
#include "Tests/LogCaptureTestHelper.h"
#include "Tests/RenderTests/Utils/AttachmentUtils.h"
#include "Tests/TestHelpers.h"

using namespace gfx::GL;

namespace GfxDriverTests {

/*
 * GfxContext tests
 *
 * Create a GfxContext and ensure that it initializes properly. These are non-fixture
 * based tests
 */
#if ENABLE_OPENGL_TESTS
TEST(GfxContextTest, CanInitOpenGL) {
  auto library = std::make_unique<Library>();
  ASSERT_NE(nullptr, library) << "Failed to create Library";
  EmptyShaderLibrary::init(*library);
  std::unique_ptr<GfxContext> gfx_context;
  EXPECT_NO_THROW(gfx_context = std::make_unique<GfxContext>(DriverType::kOpenGL,
                                                             std::move(library)));
  auto const& driver = gfx_context->getPrimaryDriver();
  EXPECT_EQ(std::string("OpenGL"), driver.getName());
  EXPECT_GT(driver.getNumGpus(), 0u);

#ifdef HAVE_VULKAN
  // Check if vulkan inits as a secondary driver
  EXPECT_NO_THROW({
    auto const& secondary = gfx_context->getDriver(DriverType::kVulkan);
    secondary.getNumGpus();
  });
#endif
  EXPECT_NO_THROW(gfx_context = nullptr);
}
#endif

#ifdef HAVE_VULKAN
TEST(GfxContextTest, CanInitVulkan) {
  auto library = std::make_unique<Library>();
  ASSERT_NE(nullptr, library) << "Failed to create Library";
  EmptyShaderLibrary::init(*library);
  std::unique_ptr<GfxContext> gfx_context;
  EXPECT_NO_THROW(gfx_context = std::make_unique<GfxContext>(DriverType::kVulkan,
                                                             std::move(library)));
  auto const& driver = gfx_context->getPrimaryDriver();
  EXPECT_EQ(std::string("Vulkan"), driver.getName());
  EXPECT_NE(0u, driver.getNumGpus());
  // Check if OpenGL inits as a secondary driver
  // (it does not. OpenGL must be initialized before vulkan if using them together
  // otherwise the driver segfaults. See [BE-4735])
  // EXPECT_NO_THROW({
  //   auto const& secondary = gfx_context->getDriver(DriverType::kOpenGL);
  //   secondary.getNumGpus();
  // });
  EXPECT_NO_THROW(gfx_context = nullptr);
}
#endif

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
  EXPECT_ANY_THROW((void)this->driver_->createDeviceContext(omnisci::empty_uuid, 0));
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
    ASSERT_NE(nullptr, vulkan_dc);
    // TODO: figure out how test against VK_NULL_HANDLE
    EXPECT_NE(nullptr, vulkan_dc->getHandle());
    EXPECT_NE(nullptr, vulkan_dc->getPhysicalDeviceHandle());
  }
}

using VulkanMemoryCreateWithUsageBitTest =
    VulkanDeviceContextTestWithParam<VkBufferUsageFlagBits>;

TEST_P(VulkanMemoryCreateWithUsageBitTest, WithUsageBit) {
  constexpr uint64_t mem_size = 1024 * 1024;
  auto const& buffer_usage = GetParam();

  for (auto& dc : this->device_contexts_) {
    auto* vulkan_dc = dynamic_cast<VulkanDeviceContext*>(dc.get());
    ASSERT_NE(vulkan_dc, nullptr);

    auto& memory_mgr = vulkan_dc->getMemoryManager();
    bool device_supports_export =
        any_bits_set(dc->getCapabilityBits() & DeviceCapabilityBits::kBufferMemoryExport);

    // create info
    VkBufferCreateInfo buffer_info = {};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = mem_size;
    buffer_info.usage = buffer_usage;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    VkExternalMemoryBufferCreateInfo external_memory_buffer_ci = {};
    if (device_supports_export) {
      external_memory_buffer_ci.sType =
          VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO;
      external_memory_buffer_ci.handleTypes =
          VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
      buffer_info.pNext = &external_memory_buffer_ci;
    }

    // create it
    VkBuffer resource_handle = {};
    VkResult result =
        vkCreateBuffer(vulkan_dc->getHandle(), &buffer_info, nullptr, &resource_handle);
    ASSERT_EQ(result, VK_SUCCESS);

    // memory requirements
    VkMemoryRequirements vk_memory_requirements = {};
    vkGetBufferMemoryRequirements(
        vulkan_dc->getHandle(), resource_handle, &vk_memory_requirements);

    // allocate memory
    VulkanMemoryMgr::allocation_ptr vulkan_allocation;
    EXPECT_NO_THROW(vulkan_allocation =
                        memory_mgr.alloc(vk_memory_requirements,
                                         VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                                         device_supports_export));

    ASSERT_NE(nullptr, vulkan_allocation);
    auto allocation_type = vulkan_allocation->getAllocationType();
    if (device_supports_export) {
      EXPECT_EQ(allocation_type, VulkanAllocation::AllocationType::kExportable);
    } else {
      EXPECT_EQ(allocation_type, VulkanAllocation::AllocationType::kGeneric);
    }
    EXPECT_EQ(mem_size, vulkan_allocation->size());

    // Bind the buffer to the memory allocation to ensure the block is valid
    result = vkBindBufferMemory(
        vulkan_dc->getHandle(), resource_handle, vulkan_allocation->getHandle(), 0);
    EXPECT_EQ(result, VK_SUCCESS);

    vkDestroyBuffer(vulkan_dc->getHandle(), resource_handle, nullptr);

    EXPECT_NO_THROW(memory_mgr.free(std::move(vulkan_allocation)));
    EXPECT_EQ(nullptr, vulkan_allocation);
  }
}

// Instantiate the tests
INSTANTIATE_TEST_SUITE_P(AllocateVulkanMemory,
                         VulkanMemoryCreateWithUsageBitTest,
                         ::testing::Values(VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                                           VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                                           VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                                           VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                                           VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
                                           VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT,
                                           VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT));
#endif

/*
 * OpenGLContext specific tests
 */
#if ENABLE_OPENGL_TESTS
TEST_F(OpenGLContextTest, OpenGLContextGLPipelinePersistenceTest) {
  // Just grab context(0) in case of multi-gpu
  auto* glcontext = dynamic_cast<OpenGLContext*>(this->device_contexts_[0].get());
  ASSERT_NE(glcontext, nullptr);

  DeviceContext::ContextGuard ctx_guard(glcontext);

  auto pipeline_descriptor = std::make_unique<gfx::PipelineDescriptor>();
  auto pipeline = glcontext->getResourceManager().createPipeline(
      "GL Pipeline Persistence", pipeline_descriptor.get(), nullptr);

  // bind and compare
  EXPECT_NO_THROW(glcontext->bindPipeline(*pipeline));
  EXPECT_NO_THROW(glcontext->comparePipeline(*pipeline));
  EXPECT_NO_THROW(glcontext->unbindPipeline());

  // now set a bunch of stuff that's not the default
  pipeline_descriptor->setEnableBlend(true);
  pipeline_descriptor->setFaceCullMode(FaceCullMode::kFront);
  // ...

  // bind and compare again
  EXPECT_NO_THROW(glcontext->bindPipeline(*pipeline));
  EXPECT_NO_THROW(glcontext->comparePipeline(*pipeline));
  EXPECT_NO_THROW(glcontext->unbindPipeline());

  // tidy up
  EXPECT_NO_THROW(glcontext->getResourceManager().destroyPipeline(std::move(pipeline)));
  EXPECT_NO_THROW(pipeline_descriptor = nullptr);
}
#endif

/*
 * ResourceManager tests
 */

// Test creating a vertex buffer. This is also covered by the BufferWrapper test below
// but can be expanded to cover any VBO specific API
TYPED_TEST(TypedDeviceContextTest, CanCreateVertexBuffer) {
  constexpr uint64_t buffer_size = 1024;
  for (auto& device : this->device_contexts_) {
    DeviceContext::ContextGuard ctx_guard(device.get(), false);
    auto& resource_mgr = device->getResourceManager();
    resource_ptr<BufferWrapper> vertex_buffer;
    std::string tracking_string("TestCanCreateVertexBuffer");
    EXPECT_NO_THROW(vertex_buffer =
                        resource_mgr.createBuffer(tracking_string,
                                                  {BufferType::kVertexBuffer,
                                                   buffer_size,
                                                   BufferUsageBits::kNone,
                                                   BufferAccessType::kDeviceLocal,
                                                   BufferAccessFreq::kStatic}));
    ASSERT_NE(nullptr, vertex_buffer);
    EXPECT_EQ(vertex_buffer->getTrackingData().origin, tracking_string);
    EXPECT_NO_THROW(resource_mgr.destroyBuffer(std::move(vertex_buffer)));
    EXPECT_EQ(nullptr, vertex_buffer);
  }
}

// Tests creating host-visible buffers.
TYPED_TEST(TypedDeviceContextTest, CanCreateHostVisibleBuffers) {
  static constexpr std::array<BufferType, 6> generic_buffer_types = {
      BufferType::kVertexBuffer,
      BufferType::kUniformBuffer,
      BufferType::kIndirectDrawVertexBuffer,
      BufferType::kIndirectDrawIndexBuffer,
      BufferType::kShaderStorageBuffer};
  constexpr uint64_t buffer_size = 1024;
  for (auto& device : this->device_contexts_) {
    DeviceContext::ContextGuard ctx_guard(device.get(), false);
    auto& resource_mgr = device->getResourceManager();

    for (auto buffer_type : generic_buffer_types) {
      resource_ptr<BufferWrapper> buffer_wrapper;
      resource_ptr<HostVisibleBufferWrapper> host_visible_buffer_wrapper;
      ScopeGuard assert_cleanup = [&]() {
        if (buffer_wrapper) {
          resource_mgr.destroyBuffer(std::move(buffer_wrapper));
        }
        if (host_visible_buffer_wrapper) {
          resource_mgr.destroyHostVisibleBuffer(std::move(host_visible_buffer_wrapper));
        }
      };

      // Test host-mapping

      // Tests the convert API
      std::string tracking_string("HostVisibleBufferConvertTest_" +
                                  to_string(buffer_type));
      EXPECT_NO_THROW(buffer_wrapper =
                          resource_mgr.createBuffer(tracking_string,
                                                    {buffer_type,
                                                     buffer_size,
                                                     BufferUsageBits::kNone,
                                                     BufferAccessType::kHostVisible,
                                                     BufferAccessFreq::kDynamic}));
      ASSERT_NE(nullptr, buffer_wrapper);
      EXPECT_EQ(buffer_wrapper->getNumBytes(), buffer_size);
      EXPECT_EQ(buffer_wrapper->getAccessType(), BufferAccessType::kHostVisible);
      EXPECT_EQ(buffer_wrapper->isMappable(), true);

      EXPECT_NO_THROW(
          host_visible_buffer_wrapper =
              resource_mgr.convertToHostVisibleBuffer(std::move(buffer_wrapper)));
      ASSERT_EQ(nullptr, buffer_wrapper);

      EXPECT_EQ(host_visible_buffer_wrapper->isMapped(), false);
      void* mapped_ptr{nullptr};
      host_visible_buffer_wrapper->map(&mapped_ptr);
      EXPECT_NE(nullptr, mapped_ptr);
      EXPECT_EQ(host_visible_buffer_wrapper->isMapped(), true);
      host_visible_buffer_wrapper->unmap();
      EXPECT_EQ(host_visible_buffer_wrapper->isMapped(), false);

      buffer_wrapper = host_visible_buffer_wrapper->releaseSourceBuffer();
      EXPECT_NE(nullptr, buffer_wrapper);

      EXPECT_NO_THROW(resource_mgr.destroyBuffer(std::move(buffer_wrapper)));
      ASSERT_EQ(nullptr, buffer_wrapper);

      EXPECT_NO_THROW(
          resource_mgr.destroyHostVisibleBuffer(std::move(host_visible_buffer_wrapper)));
      ASSERT_EQ(nullptr, host_visible_buffer_wrapper);

      // Now tests the direct create/destroy API
      EXPECT_NO_THROW(host_visible_buffer_wrapper = resource_mgr.createHostVisibleBuffer(
                          tracking_string, {buffer_type, buffer_size}));
      ASSERT_NE(nullptr, host_visible_buffer_wrapper);
      EXPECT_EQ(host_visible_buffer_wrapper->getSourceBufferWrapper().getNumBytes(),
                buffer_size);
      EXPECT_EQ(host_visible_buffer_wrapper->getSourceBufferWrapper().getAccessType(),
                BufferAccessType::kHostVisible);
      EXPECT_EQ(host_visible_buffer_wrapper->getSourceBufferWrapper().isMappable(), true);

      EXPECT_EQ(host_visible_buffer_wrapper->isMapped(), false);
      mapped_ptr = nullptr;
      host_visible_buffer_wrapper->map(&mapped_ptr);
      EXPECT_NE(nullptr, mapped_ptr);
      EXPECT_EQ(host_visible_buffer_wrapper->isMapped(), true);
      host_visible_buffer_wrapper->unmap();
      EXPECT_EQ(host_visible_buffer_wrapper->isMapped(), false);

      EXPECT_NO_THROW(
          resource_mgr.destroyHostVisibleBuffer(std::move(host_visible_buffer_wrapper)));
      ASSERT_EQ(nullptr, host_visible_buffer_wrapper);
    }
  }
}

// Test resource_ptr, shared_resource_ptr, with generic Buffer types
TYPED_TEST(TypedDeviceContextTest, ResourcePtrBufferWrapperTest) {
  static constexpr std::array<BufferType, 5> generic_buffer_types = {
      BufferType::kVertexBuffer,
      BufferType::kUniformBuffer,
      BufferType::kIndirectDrawVertexBuffer,
      BufferType::kIndirectDrawIndexBuffer,
      BufferType::kShaderStorageBuffer};
  constexpr uint64_t buffer_size = 1024;
  for (auto& device : this->device_contexts_) {
    DeviceContext::ContextGuard ctx_guard(device.get(), false);
    auto& resource_mgr = device->getResourceManager();
    auto initial_resource_stats = resource_mgr.getStats();

    for (auto buffer_type : generic_buffer_types) {
      resource_ptr<BufferWrapper> buffer_wrapper;
      std::string tracking_string("ResourcePtrBufferWrapperTest_" +
                                  to_string(buffer_type));
      // Test unique resource_ptr
      EXPECT_NO_THROW(buffer_wrapper =
                          resource_mgr.createBuffer(tracking_string,
                                                    {buffer_type,
                                                     buffer_size,
                                                     BufferUsageBits::kNone,
                                                     BufferAccessType::kDeviceLocal,
                                                     BufferAccessFreq::kStatic}));
      ASSERT_NE(nullptr, buffer_wrapper);
      EXPECT_EQ(buffer_wrapper->getTrackingData().origin, tracking_string);
      EXPECT_NO_THROW(resource_mgr.destroyBuffer(std::move(buffer_wrapper)));
      EXPECT_EQ(nullptr, buffer_wrapper);

      // Test shared_resource_ptr
      EXPECT_NO_THROW(buffer_wrapper =
                          resource_mgr.createBuffer(tracking_string,
                                                    {BufferType::kVertexBuffer,
                                                     buffer_size,
                                                     BufferUsageBits::kNone,
                                                     BufferAccessType::kDeviceLocal,
                                                     BufferAccessFreq::kStatic}));
      ASSERT_NE(nullptr, buffer_wrapper);

      auto shared_1 = make_shared_resource_ptr(std::move(buffer_wrapper));
      EXPECT_EQ(nullptr, buffer_wrapper);  // test resource_ptr wrapper nulls pointer
      EXPECT_EQ(1, shared_1.use_count());
      auto shared_2 = shared_1;
      EXPECT_EQ(shared_1.get(), shared_2.get());
      EXPECT_EQ(2, shared_1.use_count());
      EXPECT_NO_THROW(resource_mgr.releaseSharedBuffer(std::move(shared_1)));
      EXPECT_EQ(nullptr, shared_1);
      EXPECT_EQ(1, shared_2.use_count());
      EXPECT_NO_THROW(resource_mgr.releaseSharedBuffer(std::move(shared_2)));
      EXPECT_EQ(nullptr, shared_2);
    }
    EXPECT_EQ(initial_resource_stats, resource_mgr.getStats());
  }
}

ImageUsageBits pixel_format_to_image_usage_bits(PixelFormat format) {
  switch (format) {
    case PixelFormat::kR8:
    case PixelFormat::kRG8:
    case PixelFormat::kRGBA8:
    case PixelFormat::kR32UI:
    case PixelFormat::kR32I:
      return ImageUsageBits::kColorAttachmentBit;
    case PixelFormat::kDepth:
    case PixelFormat::kDepthHighP:
    case PixelFormat::kDepthStencil:
    case PixelFormat::kDepthStencilHighP:
      return ImageUsageBits::kDepthStencilAttachmentBit;
    case PixelFormat::kCOUNT:
      CHECK(false);
  }
  UNREACHABLE();
  return ImageUsageBits::kNone;
}

// Test create / destroy of Texture2d and Texture2dArray with all required formats. Should
// be expanded in the future for more API coverage (SamplerState etc)
TYPED_TEST(TypedDeviceContextTest, CanCreateTextureTest) {
  static constexpr std::array<PixelFormat, static_cast<size_t>(PixelFormat::kCOUNT)>
      pixel_formats{{PixelFormat::kR8,
                     PixelFormat::kRG8,
                     PixelFormat::kRGBA8,
                     PixelFormat::kR32UI,
                     PixelFormat::kR32I,
                     PixelFormat::kDepth,
                     PixelFormat::kDepthHighP,
                     PixelFormat::kDepthStencil,
                     PixelFormat::kDepthStencilHighP}};

  static std::set<PixelFormat> exportable_format_set{
      PixelFormat::kRGBA8, PixelFormat::kR32UI, PixelFormat::kR32I};

  constexpr uint32_t width = 512;
  constexpr uint32_t height = 386;  // test non-power of 2
  for (auto& device : this->device_contexts_) {
    DeviceContext::ContextGuard ctx_guard(device.get(), false);
#ifdef HAVE_VULKAN
    bool device_supports_export = false;
    if constexpr (std::is_same_v<TypeParam, VulkanDriver>) {
      device_supports_export = any_bits_set(device->getCapabilityBits() &
                                            DeviceCapabilityBits::kImageMemoryExport);
      if (!device_supports_export) {
        std::cerr << "Image memory export not supported on device. Skipping export test."
                  << std::endl;
      }
    }
#endif  // HAVE_VULKAN
    auto& resource_mgr = device->getResourceManager();
    auto initial_resource_stats = resource_mgr.getStats();
    for (auto const& pixel_format : pixel_formats) {
      auto usage_bits = pixel_format_to_image_usage_bits(pixel_format);
      bool should_export = false;
#ifdef HAVE_VULKAN
      if constexpr (std::is_same_v<TypeParam, VulkanDriver>) {
        should_export =
            device_supports_export && exportable_format_set.count(pixel_format);
      }
#endif  // HAVE_VULKAN
      if (should_export) {
        usage_bits = usage_bits | ImageUsageBits::kExternalApi;
      }

      // Texture2d
      {
        resource_ptr<Texture2d> texture;
        std::string tracking_string("CanCreateTextureTest_" + to_string(pixel_format));
        EXPECT_NO_THROW(texture = resource_mgr.createTexture2d(
                            tracking_string, width, height, pixel_format, 1, usage_bits));
        ASSERT_NE(nullptr, texture);
        EXPECT_EQ(texture->getTrackingData().origin, tracking_string);
        EXPECT_EQ(texture->getPixelFormat(), pixel_format);
        EXPECT_EQ(texture->getWidth(), width);
        EXPECT_EQ(texture->getHeight(), height);
#ifdef HAVE_VULKAN
        if (should_export) {
          auto* vk_texture = static_cast<VulkanTexture2d*>(texture.get());
          auto* vk_alloc = vk_texture->getMemoryAllocation();
          ASSERT_EQ(vk_alloc->getAllocationType(),
                    VulkanAllocation::AllocationType::kExportable);
          auto* vk_exp_alloc = static_cast<VulkanExportableAllocation*>(vk_alloc);
          EXPECT_NE(vk_exp_alloc->exportHandle(), 0);
        }
#endif  // HAVE_VULKAN
        EXPECT_NO_THROW(resource_mgr.destroyTexture2d(std::move(texture)));
        EXPECT_EQ(nullptr, texture);
      }

      // Texture2dArray
      {
        constexpr uint32_t array_depth = 4;
        resource_ptr<Texture2dArray> texture_array;
        std::string tracking_string("CanCreateTextureArrayTest_" +
                                    to_string(pixel_format));
        EXPECT_NO_THROW(texture_array = resource_mgr.createTexture2dArray(tracking_string,
                                                                          width,
                                                                          height,
                                                                          array_depth,
                                                                          pixel_format,
                                                                          1,
                                                                          usage_bits));
        ASSERT_NE(nullptr, texture_array);
        EXPECT_EQ(texture_array->getTrackingData().origin, tracking_string);
        EXPECT_EQ(texture_array->getPixelFormat(), pixel_format);
        EXPECT_EQ(texture_array->getWidth(), width);
        EXPECT_EQ(texture_array->getHeight(), height);
        EXPECT_EQ(texture_array->getDepth(), array_depth);
#ifdef HAVE_VULKAN
        if (should_export) {
          auto* vk_texture_array =
              static_cast<VulkanTexture2dArray*>(texture_array.get());
          auto* vk_alloc = vk_texture_array->getMemoryAllocation();
          ASSERT_EQ(vk_alloc->getAllocationType(),
                    VulkanAllocation::AllocationType::kExportable);
          auto* vk_exp_alloc = static_cast<VulkanExportableAllocation*>(vk_alloc);
          EXPECT_NE(vk_exp_alloc->exportHandle(), 0);
        }
#endif  // HAVE_VULKAN
        EXPECT_NO_THROW(resource_mgr.destroyTexture2dArray(std::move(texture_array)));
        EXPECT_EQ(nullptr, texture_array);
      }
    }
    EXPECT_EQ(initial_resource_stats, resource_mgr.getStats());
  }
}

namespace {

std::vector<uint8_t> make_ramp_pixels(const uint32_t width,
                                      const uint32_t height,
                                      const uint32_t layer_count) {
  std::vector<uint8_t> pixels(width * height * layer_count * 4);
  auto* pixel_data = pixels.data();
  for (uint32_t l = 0; l < layer_count; l++) {
    for (uint32_t y = 0; y < height; y++) {
      for (uint32_t x = 0; x < width; x++) {
        *pixel_data++ = static_cast<uint8_t>(255.0f * float(x) / float(width));
        *pixel_data++ = static_cast<uint8_t>(255.0f * float(y) / float(height));
        *pixel_data++ = static_cast<uint8_t>(255.0f * float(l) / float(layer_count));
        *pixel_data++ = (uint8_t)255;
      }
    }
  }
  return pixels;
}

std::vector<uint8_t> make_black_pixels(const uint32_t width,
                                       const uint32_t height,
                                       const uint32_t layer_count) {
  std::vector<uint8_t> pixels(width * height * layer_count * 4);
  std::memset(pixels.data(), 0, pixels.size());
  return pixels;
}

}  // namespace

TYPED_TEST(TypedDeviceContextTest, FramebufferAttachmentClear) {
  static constexpr uint32_t kWidth = 512;
  static constexpr uint32_t kHeight = 512;
  static constexpr PixelFormat kColorFormat = PixelFormat::kRGBA8;

  for (auto& device : this->device_contexts_) {
    DeviceContext::ContextGuard ctx_guard(device.get(), false);
    auto& resource_mgr = device->getResourceManager();

    // Create AttachmentManager and Textures
    // attachment manager and textures
    auto attachments =
        build_attachments(resource_mgr,
                          kWidth,
                          kHeight,
                          {{kColorFormat, Framebuffer::Attachment::kColor0},
                           {kColorFormat, Framebuffer::Attachment::kColor1}});

    resource_ptr<RenderPass> render_pass;
    resource_ptr<Framebuffer> framebuffer;
    ScopeGuard assert_cleanup = [&]() {
      if (framebuffer) {
        resource_mgr.destroyFramebuffer(std::move(framebuffer));
      }
      if (render_pass) {
        resource_mgr.destroyRenderPass(std::move(render_pass));
      }
      for (auto& texture : attachments.textures) {
        if (texture) {
          resource_mgr.destroyTexture2d(std::move(texture));
        }
      }
    };

    // Create a RenderPass
    // We'te going to prefill the attachments with a ramp, so don't clear them
    ASSERT_NO_THROW(render_pass =
                        resource_mgr.createRenderPass("FramebufferAttachmentClear test",
                                                      attachments.attachment_mgr,
                                                      RenderPass::ClearBits::kNone,
                                                      ImageLayout::kShaderReadOnly,
                                                      ImageLayout::kTransferSrc,
                                                      {}));
    ASSERT_NO_THROW(framebuffer =
                        resource_mgr.createFramebuffer("FramebufferAttachmentClear test",
                                                       *render_pass,
                                                       attachments.attachment_mgr,
                                                       kWidth,
                                                       kHeight,
                                                       1));

    auto ramp_pixels = make_ramp_pixels(kWidth, kHeight, 1);
    auto black_pixels = make_black_pixels(kWidth, kHeight, 1);
    std::vector<uint8_t> read_pixels(kWidth * kHeight *
                                     pixelFormatDataSize(kColorFormat));

    // Fill attachment textures
    for (auto& texture : attachments.textures) {
      ASSERT_NO_THROW(
          texture->setPixels(kWidth, kHeight, kColorFormat, ramp_pixels.data()));
    }

    // Clear attachment kColor0
    // clearFramebufferAttachment must occur within a RenderPass
    device->getCommandExecutor().setRenderArea(0, 0, kWidth, kHeight);
    ASSERT_NO_THROW(
        device->getCommandList()
            .beginRenderPass(*render_pass, *framebuffer)
            .clearFramebufferAttachment(*framebuffer, Framebuffer::Attachment::kColor1)
            .endRenderPass()
            .flush());

    // read the pixels back and ensure color0 is still ramp and color1 is black
    ASSERT_NO_THROW(attachments.textures[0]->getPixels(
        kWidth, kHeight, kColorFormat, read_pixels.data(), read_pixels.size()));
    EXPECT_TRUE(read_pixels == ramp_pixels);

    ASSERT_NO_THROW(attachments.textures[1]->getPixels(
        kWidth, kHeight, kColorFormat, read_pixels.data(), read_pixels.size()));
    EXPECT_TRUE(read_pixels == black_pixels);

    // destroy everything
    EXPECT_NO_THROW(resource_mgr.destroyFramebuffer(std::move(framebuffer)));
    EXPECT_NO_THROW(resource_mgr.destroyRenderPass(std::move(render_pass)));
    for (auto& texture : attachments.textures) {
      EXPECT_NO_THROW(resource_mgr.destroyTexture2d(std::move(texture)));
    }
  }
}

TYPED_TEST(TypedDeviceContextTest, Texture2dSetGetAndClear) {
  static constexpr uint32_t kFullWidth = 512;
  static constexpr uint32_t kFullHeight = 512;
  static constexpr PixelFormat kPixelFormat = PixelFormat::kRGBA8;
  static ImageUsageBits kUsageBits = ImageUsageBits::kSampledBit |
                                     ImageUsageBits::kTransferSrcBit |
                                     ImageUsageBits::kTransferDestBit;
  for (auto& device : this->device_contexts_) {
    DeviceContext::ContextGuard ctx_guard(device.get(), false);
    auto& resource_mgr = device->getResourceManager();

    resource_ptr<Texture2d> texture;
    ASSERT_NO_THROW(texture = resource_mgr.createTexture2d("Test Texture2dSetGetAndClear",
                                                           kFullWidth,
                                                           kFullHeight,
                                                           kPixelFormat,
                                                           1,
                                                           kUsageBits,
                                                           TextureSamplerState(),
                                                           nullptr));

    ScopeGuard assert_cleanup = [&]() {
      if (texture) {
        resource_mgr.destroyTexture2d(std::move(texture));
      }
    };

    auto ramp_pixels = make_ramp_pixels(kFullWidth, kFullHeight, 1);
    auto black_pixels = make_black_pixels(kFullWidth, kFullHeight, 1);

    // Test setPixels and getPixels
    ASSERT_NO_THROW(
        texture->setPixels(kFullWidth, kFullHeight, kPixelFormat, ramp_pixels.data()));

    std::vector<uint8_t> read_pixels(kFullWidth * kFullHeight *
                                     pixelFormatDataSize(kPixelFormat));
    ASSERT_NO_THROW(texture->getPixels(
        kFullWidth, kFullHeight, kPixelFormat, read_pixels.data(), read_pixels.size()));

    // Must pass or clear test is meaningless
    ASSERT_TRUE(read_pixels == ramp_pixels);

    // Test clearPixels and getPixels
    ASSERT_NO_THROW(texture->clearPixels());
    ASSERT_NO_THROW(texture->getPixels(
        kFullWidth, kFullHeight, kPixelFormat, read_pixels.data(), read_pixels.size()));

    EXPECT_TRUE(read_pixels == black_pixels);

    EXPECT_NO_THROW(resource_mgr.destroyTexture2d(std::move(texture)));
  }
}

TYPED_TEST(TypedDeviceContextTest, Texture2dArraySetGetAndClear) {
  static constexpr uint32_t kFullWidth = 512;
  static constexpr uint32_t kFullHeight = 512;
  static constexpr uint32_t kLayerCount = 4;
  static constexpr PixelFormat kPixelFormat = PixelFormat::kRGBA8;
  static ImageUsageBits kUsageBits = ImageUsageBits::kSampledBit |
                                     ImageUsageBits::kTransferSrcBit |
                                     ImageUsageBits::kTransferDestBit;
  for (auto& device : this->device_contexts_) {
    DeviceContext::ContextGuard ctx_guard(device.get(), false);
    auto& resource_mgr = device->getResourceManager();

    resource_ptr<Texture2dArray> texture_array;
    ASSERT_NO_THROW(texture_array = resource_mgr.createTexture2dArray(
                        "Test Texture2dArraySetGetAndClear",
                        kFullWidth,
                        kFullHeight,
                        kLayerCount,
                        kPixelFormat,
                        1,
                        kUsageBits,
                        TextureSamplerState()));

    ScopeGuard assert_cleanup = [&]() {
      if (texture_array) {
        resource_mgr.destroyTexture2dArray(std::move(texture_array));
      }
    };

    // Just make the cpu buffers extra wide to accommodate the extra layers
    auto ramp_pixels = make_ramp_pixels(kFullWidth, kFullHeight, kLayerCount);
    auto black_pixels = make_black_pixels(kFullWidth, kFullHeight, kLayerCount);

    // Test setPixels and getPixels
    ASSERT_NO_THROW(texture_array->setPixels(
        kFullWidth, kFullHeight, kLayerCount, kPixelFormat, ramp_pixels.data()));

    std::vector<uint8_t> read_pixels(kFullWidth * kFullHeight * kLayerCount *
                                     pixelFormatDataSize(kPixelFormat));
    ASSERT_NO_THROW(texture_array->getPixels(kFullWidth,
                                             kFullHeight,
                                             kLayerCount,
                                             kPixelFormat,
                                             read_pixels.data(),
                                             read_pixels.size()));

    // Must pass or clear test is meaningless
    ASSERT_TRUE(read_pixels == ramp_pixels);

    // Test clearPixels and getPixels
    ASSERT_NO_THROW(texture_array->clearPixels());
    ASSERT_NO_THROW(texture_array->getPixels(kFullWidth,
                                             kFullHeight,
                                             kLayerCount,
                                             kPixelFormat,
                                             read_pixels.data(),
                                             read_pixels.size()));

    EXPECT_TRUE(read_pixels == black_pixels);

    EXPECT_NO_THROW(resource_mgr.destroyTexture2dArray(std::move(texture_array)));
  }
}

/*
 * Framebuffer
 */
TYPED_TEST(TypedDeviceContextTest, CanCreateAndResizeFramebuffer) {
  constexpr uint32_t size_1 = 256;
  constexpr uint32_t size_2 = 300;
  for (auto& device : this->device_contexts_) {
    DeviceContext::ContextGuard ctx_guard(device.get(), false);
    auto& resource_mgr = device->getResourceManager();
    auto initial_resource_stats = resource_mgr.getStats();
    AttachmentManager attachment_mgr;

    resource_ptr<Texture2d> texture;
    resource_ptr<RenderPass> render_pass;
    resource_ptr<Framebuffer> framebuffer;
    ScopeGuard assert_cleanup = [&]() {
      if (render_pass) {
        resource_mgr.destroyRenderPass(std::move(render_pass));
      }
      if (framebuffer) {
        resource_mgr.destroyFramebuffer(std::move(framebuffer));
      }
      if (texture) {
        resource_mgr.destroyTexture2d(std::move(texture));
      }
    };

    // Attachment texture
    ASSERT_NO_THROW(
        texture = resource_mgr.createTexture2d("Test Framebuffer Attachment",
                                               size_1,
                                               size_1,
                                               PixelFormat::kRGBA8,
                                               1,
                                               ImageUsageBits::kColorAttachmentBit |
                                                   ImageUsageBits::kTransferSrcBit |
                                                   ImageUsageBits::kTransferDestBit));
    attachment_mgr.setAttachment(Framebuffer::Attachment::kColor0, texture.get());

    // RenderPass
    ASSERT_NO_THROW(render_pass =
                        resource_mgr.createRenderPass("Test RenderPass",
                                                      attachment_mgr,
                                                      gfx::RenderPass::ClearBits::kAll,
                                                      ImageLayout::kUndefined,
                                                      ImageLayout::kAttachment));

    // Framebuffer
    ASSERT_NO_THROW(
        framebuffer = resource_mgr.createFramebuffer(
            "Test Framebuffer", *render_pass, attachment_mgr, size_1, size_1, 1));
    EXPECT_EQ(resource_mgr.getStats().num_framebuffers,
              initial_resource_stats.num_framebuffers + 1);

    EXPECT_NO_THROW(framebuffer->resize(size_2, size_2));

    EXPECT_NO_THROW(resource_mgr.destroyRenderPass(std::move(render_pass)));
    EXPECT_NO_THROW(resource_mgr.destroyFramebuffer(std::move(framebuffer)));
    attachment_mgr.clear();
    EXPECT_NO_THROW(resource_mgr.destroyTexture2d(std::move(texture)));
    EXPECT_EQ(resource_mgr.getStats(), initial_resource_stats);
  }
}

/*
 * Parameterized tests
 */
#if ENABLE_OPENGL_TESTS
using GLBufferCreateWithSizeTest = OpenGLContextTestWithParam<uint64_t>;

// Test to run per-parameter in the suite
TEST_P(GLBufferCreateWithSizeTest, WithSize) {
  auto const& buffer_size = GetParam();
  for (auto& device : this->device_contexts_) {
    DeviceContext::ContextGuard ctx_guard(device.get(), false);
    auto& resource_mgr = device->getResourceManager();
    resource_ptr<BufferWrapper> vertex_buffer{};
    EXPECT_NO_THROW(vertex_buffer =
                        resource_mgr.createBuffer("CreateSizedBufferTests",
                                                  {BufferType::kVertexBuffer,
                                                   buffer_size,
                                                   BufferUsageBits::kNone,
                                                   BufferAccessType::kDeviceLocal,
                                                   BufferAccessFreq::kStatic}));
    ASSERT_NE(nullptr, vertex_buffer);
    auto const& tracking_data = vertex_buffer->getTrackingData();
    EXPECT_EQ(tracking_data.origin, std::string("CreateSizedBufferTests"));
    EXPECT_NO_THROW(resource_mgr.destroyBuffer(std::move(vertex_buffer)));
    EXPECT_EQ(nullptr, vertex_buffer);
  }
}

// Instantiate the tests
INSTANTIATE_TEST_SUITE_P(CreateBuffers,
                         GLBufferCreateWithSizeTest,
                         ::testing::Values(32, 128, 512, 1024));

/*
 * GL Shader
 */
using GLShaderTest =
    DeviceContextTest<::testing::Test, GL::OpenGLDriver, QueryRendererShaderLibrary>;
TEST_F(GLShaderTest, CanCreateShaderWithBuildersGL) {
  auto caches = this->gfx_context_->getShaderManager().createCacheVectorFromTemplate(
      {{"Rendering/SMAAPassThru.vert"}, {"Rendering/SeparateMultiSample.frag"}});
  for (auto& device : this->device_contexts_) {
    DeviceContext::ContextGuard ctx_guard(device.get(), false);
    EXPECT_TRUE(device->getLimits().areValid());
    auto& gl_resource_mgr =
        static_cast<GL::GLResourceManager&>(device->getResourceManager());
    auto initial_resource_stats = gl_resource_mgr.getStats();
    resource_ptr<GL::GLShaderProgram> shader_program;
    EXPECT_NO_THROW(shader_program = gl_resource_mgr.createShaderProgram(
                        "Test Shader Program", caches));
    ASSERT_NE(shader_program, nullptr);
    EXPECT_EQ(gl_resource_mgr.getStats().num_shader_programs,
              initial_resource_stats.num_shader_programs + 1);
    EXPECT_NO_THROW(gl_resource_mgr.destroyShaderProgram(std::move(shader_program)));
    EXPECT_EQ(shader_program, nullptr);
    EXPECT_EQ(gl_resource_mgr.getStats(), initial_resource_stats);
  }
}
#endif

#ifdef HAVE_VULKAN

/*
 * Vulkan Shaders and Materials
 */

using VulkanShaderTest =
    DeviceContextTest<::testing::Test, VulkanDriver, QueryRendererShaderLibrary>;
TEST_F(VulkanShaderTest, CanCreateShaderWithBuildersVulkan) {
  ShaderCacheShPtrVector caches;
  ASSERT_NO_THROW(
      caches = this->gfx_context_->getShaderManager().createCacheVectorFromTemplate(
          {{"Rendering/SMAAPassThru.vert"}, {"Rendering/SeparateMultiSample.frag"}}));
  ASSERT_NE(caches.size(), size_t{0});
  ASSERT_NE(caches[0]->getSpirv().size(), size_t{0});
  ASSERT_NE(caches[1]->getSpirv().size(), size_t{0});

  for (auto& device : this->device_contexts_) {
    EXPECT_TRUE(device->getLimits().areValid());
    auto& vk_resource_mgr =
        static_cast<VulkanResourceManager&>(device->getResourceManager());
    auto initial_resource_stats = vk_resource_mgr.getStats();
    resource_ptr<VulkanShaderModule> shader_module_vert, shader_module_frag;
    ScopeGuard assert_cleanup = [&]() {
      if (shader_module_vert) {
        vk_resource_mgr.destroyShaderModule(std::move(shader_module_vert));
      }
      if (shader_module_frag) {
        vk_resource_mgr.destroyShaderModule(std::move(shader_module_frag));
      }
    };

    EXPECT_NO_THROW(shader_module_vert = vk_resource_mgr.createShaderModule(
                        "Test Vert ShaderModule", caches[0]));
    EXPECT_NO_THROW(shader_module_frag = vk_resource_mgr.createShaderModule(
                        "Test Frag ShaderModule", caches[1]));
    ASSERT_NE(shader_module_vert, nullptr);
    ASSERT_NE(shader_module_frag, nullptr);
    EXPECT_EQ(vk_resource_mgr.getStats().num_shader_modules,
              initial_resource_stats.num_shader_modules + 2);

    EXPECT_NO_THROW(vk_resource_mgr.destroyShaderModule(std::move(shader_module_vert)));
    EXPECT_NO_THROW(vk_resource_mgr.destroyShaderModule(std::move(shader_module_frag)));
    EXPECT_EQ(shader_module_vert, nullptr);
    EXPECT_EQ(shader_module_frag, nullptr);
    EXPECT_EQ(vk_resource_mgr.getStats(), initial_resource_stats);
  }
}

using VulkanMaterialTest =
    DeviceContextTest<::testing::Test, VulkanDriver, GfxDriverTestShaderLibrary>;
TEST_F(VulkanMaterialTest, CanUpdateDescriptors) {
  ShaderCacheShPtrVector caches;
  ASSERT_NO_THROW(
      caches = this->gfx_context_->getShaderManager().createCacheVectorFromTemplate(
          {{"DriverTests/fullScreenTriangle.vert"},
           {"DriverTests/descriptorTest.frag"}}));
  ASSERT_NE(caches.size(), size_t{0});
  ASSERT_NE(caches[0]->getSpirv().size(), size_t{0});
  ASSERT_NE(caches[1]->getSpirv().size(), size_t{0});

  for (auto& device : this->device_contexts_) {
    auto& vk_resource_mgr =
        static_cast<VulkanResourceManager&>(device->getResourceManager());

    static constexpr uint32_t kTextureWidth = 64;
    static constexpr uint32_t kTextureHeight = 64;
    static constexpr uint32_t kTextureArrayDepth = 4;
    static constexpr int kVectorSize = 4;
    static constexpr PixelFormat kPixelFormat = PixelFormat::kRGBA8;
    static ImageUsageBits kUsageBits = ImageUsageBits::kSampledBit;

    resource_ptr<Texture2d> texture;
    resource_ptr<Texture2dArray> texture_array;
    std::vector<resource_ptr<Texture2dArray>> array_of_texture_arrays(kVectorSize);
    std::unique_ptr<Material> material;

    ScopeGuard resource_cleanup = [&]() {
      material = nullptr;
      if (texture) {
        vk_resource_mgr.destroyTexture2d(std::move(texture));
      }
      if (texture_array) {
        vk_resource_mgr.destroyTexture2dArray(std::move(texture_array));
      }
      for (auto& texture_array : array_of_texture_arrays) {
        if (texture_array) {
          vk_resource_mgr.destroyTexture2dArray(std::move(texture_array));
        }
      }
    };

    ASSERT_NO_THROW(texture = vk_resource_mgr.createTexture2d("Test CanUpdateDescriptors",
                                                              kTextureWidth,
                                                              kTextureHeight,
                                                              kPixelFormat,
                                                              1,
                                                              kUsageBits));

    auto create_texture_array = [&]() -> resource_ptr<Texture2dArray> {
      return vk_resource_mgr.createTexture2dArray("Test CanUpdateDescriptors",
                                                  kTextureWidth,
                                                  kTextureHeight,
                                                  kTextureArrayDepth,
                                                  kPixelFormat,
                                                  1,
                                                  kUsageBits);
    };

    ASSERT_NO_THROW(texture_array = create_texture_array());

    for (auto& texture_array : array_of_texture_arrays) {
      ASSERT_NO_THROW(texture_array = create_texture_array());
    }

    // material
    material = vk_resource_mgr.createMaterial("CanUpdateDescriptors Test", caches);
    ASSERT_NE(material, nullptr);

    material->setSamplerAttribute("sampler2d", *texture);
    material->setSamplerAttribute("sampler2dArray", *texture_array);
    material->setSamplerArrayAttribute("arrayOfSampler2dArray", array_of_texture_arrays);

    material->updateDescriptorSets();
  }
}

/*
 * Vulkan Texture Pixel Manipulation
 */

namespace {

void set_pixels(StagingContext& staging_context,
                Texture2d* texture_or_null,
                Texture2dArray* texture_array_or_null,
                const std::vector<uint8_t>& pixels,
                const uint64_t full_image_size_bytes,
                const uint32_t layer_count,
                const uint32_t set_width,
                const uint32_t set_height,
                const uint32_t full_width,
                const uint32_t full_height) {
  auto* staging_buffer = static_cast<VulkanBaseBuffer*>(
      staging_context.acquireStagingBuffer(full_image_size_bytes));
  CHECK(staging_buffer);
  void* buffer_data{nullptr};
  VulkanHostVisibleBufferWrapper::mapImpl(*staging_buffer, &buffer_data);
  CHECK(buffer_data);
  ScopeGuard release_staging = [&] {
    if (texture_or_null) {
      staging_context.releaseStagingBuffer(texture_or_null);
    } else if (texture_array_or_null) {
      staging_context.releaseStagingBuffer(texture_array_or_null);
    } else {
      CHECK(false);
    }
  };
  auto const src_line_bytes = set_width * 4;
  auto const dst_line_bytes = full_width * 4;
  auto const src_layer_bytes = set_width * set_height * 4;
  auto const dst_layer_bytes = full_width * full_height * 4;
  for (uint32_t l = 0; l < layer_count; l++) {
    auto const* src_line = pixels.data() + (src_layer_bytes * l);
    auto* dst_line = static_cast<unsigned char*>(buffer_data) + (dst_layer_bytes * l);
    for (uint32_t y = 0; y < set_height; y++) {
      std::memcpy(dst_line, src_line, src_line_bytes);
      src_line += src_line_bytes;
      dst_line += dst_line_bytes;
    }
  }
}

}  // namespace

//
// Test texture transfer using StagingContext directly
//

TEST_F(VulkanDeviceContextTest, StagingContextTest) {
  static constexpr uint32_t kFullWidth = 1024;
  static constexpr uint32_t kFullHeight = 1024;
  static constexpr uint32_t kRegionWidth = 1023;
  static constexpr uint32_t kRegionHeight = 1023;
  for (auto& device : this->device_contexts_) {
    EXPECT_TRUE(device->getLimits().areValid());
    auto& vk_resource_mgr =
        static_cast<VulkanResourceManager&>(device->getResourceManager());
    auto const& vk_device = static_cast<const VulkanDeviceContext&>(*device);
    auto& staging = vk_device.getStagingContext();

    // create some content
    auto ramp_pixels = make_ramp_pixels(kFullWidth, kFullHeight, 1);
    auto region_ramp_pixels = make_ramp_pixels(kRegionWidth, kRegionHeight, 1);

    // image sizes
    const uint64_t full_image_size_bytes = kFullWidth * kFullHeight * 4;
    const uint64_t region_image_size_bytes = kRegionWidth * kRegionHeight * 4;

    // prepare to get pixels
    std::vector<uint8_t> full_get_pixels(full_image_size_bytes);
    std::vector<uint8_t> region_get_pixels(region_image_size_bytes);

    // create an empty texture (usage: sampled + transfer source + transfer dest)
    resource_ptr<Texture2d> texture;
    ASSERT_NO_THROW(texture = vk_resource_mgr.createTexture2d(
                        "simple texture",
                        kFullWidth,
                        kFullHeight,
                        PixelFormat::kRGBA8,
                        1,
                        ImageUsageBits::kSampledBit | ImageUsageBits::kTransferSrcBit |
                            ImageUsageBits::kTransferDestBit,
                        TextureSamplerState(),
                        nullptr));
    auto& vk_texture = static_cast<gfx::VulkanTexture2d&>(*texture);

    // set pixels (undefined to shader-read)
    EXPECT_NO_THROW(set_pixels(staging,
                               texture.get(),
                               nullptr,
                               ramp_pixels,
                               full_image_size_bytes,
                               1,
                               kFullWidth,
                               kFullHeight,
                               kFullWidth,
                               kFullHeight));

    // get pixels
    EXPECT_NO_THROW(
        staging.getPixels(vk_texture.getImage(),
                          kFullWidth,
                          kFullHeight,
                          1,
                          PixelFormat::kRGBA8,
                          reinterpret_cast<std::byte*>(full_get_pixels.data()),
                          full_image_size_bytes));

    // compare with ramp
    EXPECT_EQ(ramp_pixels, full_get_pixels);

    // set pixels with ramp again
    EXPECT_NO_THROW(set_pixels(staging,
                               texture.get(),
                               nullptr,
                               ramp_pixels,
                               full_image_size_bytes,
                               1,
                               kFullWidth,
                               kFullHeight,
                               kFullWidth,
                               kFullHeight));

    // get pixels again
    EXPECT_NO_THROW(
        staging.getPixels(vk_texture.getImage(),
                          kFullWidth,
                          kFullHeight,
                          1,
                          PixelFormat::kRGBA8,
                          reinterpret_cast<std::byte*>(full_get_pixels.data()),
                          full_image_size_bytes));

    // compare with ramp
    EXPECT_EQ(ramp_pixels, full_get_pixels);

    // set sub-region
    EXPECT_NO_THROW(set_pixels(staging,
                               texture.get(),
                               nullptr,
                               region_ramp_pixels,
                               full_image_size_bytes,
                               1,
                               kRegionWidth,
                               kRegionHeight,
                               kFullWidth,
                               kFullHeight));

    // get sub-region
    EXPECT_NO_THROW(
        staging.getPixels(vk_texture.getImage(),
                          kRegionWidth,
                          kRegionHeight,
                          1,
                          PixelFormat::kRGBA8,
                          reinterpret_cast<std::byte*>(region_get_pixels.data()),
                          region_image_size_bytes));

    // compare
    EXPECT_EQ(region_ramp_pixels, region_get_pixels);

    // done
    EXPECT_NO_THROW(vk_resource_mgr.destroyTexture2d(std::move(texture)));
  }
}

TEST_F(VulkanDeviceContextTest, StagingContextArrayTest) {
  static constexpr uint32_t kFullWidth = 1024;
  static constexpr uint32_t kFullHeight = 1024;
  static constexpr uint32_t kRegionWidth = 1023;
  static constexpr uint32_t kRegionHeight = 1023;
  static constexpr uint32_t kLayerCount = 4;
  for (auto& device : this->device_contexts_) {
    EXPECT_TRUE(device->getLimits().areValid());
    auto& vk_resource_mgr =
        static_cast<VulkanResourceManager&>(device->getResourceManager());
    auto const& vk_device = static_cast<const VulkanDeviceContext&>(*device);
    auto& staging = vk_device.getStagingContext();

    // create some content
    auto ramp_pixels = make_ramp_pixels(kFullWidth, kFullHeight, kLayerCount);
    auto region_ramp_pixels = make_ramp_pixels(kRegionWidth, kRegionHeight, kLayerCount);

    // image sizes
    const uint64_t full_image_size_bytes = kFullWidth * kFullHeight * kLayerCount * 4;
    const uint64_t region_image_size_bytes =
        kRegionWidth * kRegionHeight * kLayerCount * 4;

    // prepare to get pixels
    std::vector<uint8_t> full_get_pixels(full_image_size_bytes);
    std::vector<uint8_t> region_get_pixels(region_image_size_bytes);

    // create an empty texture (usage: sampled + transfer source + transfer dest)
    resource_ptr<Texture2dArray> texture_array;
    EXPECT_NO_THROW(texture_array = vk_resource_mgr.createTexture2dArray(
                        "simple texture array",
                        kFullWidth,
                        kFullHeight,
                        kLayerCount,
                        PixelFormat::kRGBA8,
                        1,
                        ImageUsageBits::kSampledBit | ImageUsageBits::kTransferSrcBit |
                            ImageUsageBits::kTransferDestBit,
                        TextureSamplerState()));
    auto& vk_texture_array = static_cast<gfx::VulkanTexture2dArray&>(*texture_array);

    // set pixels (undefined to shader-read)
    EXPECT_NO_THROW(set_pixels(staging,
                               nullptr,
                               texture_array.get(),
                               ramp_pixels,
                               full_image_size_bytes,
                               kLayerCount,
                               kFullWidth,
                               kFullHeight,
                               kFullWidth,
                               kFullHeight));

    // get pixels
    EXPECT_NO_THROW(
        staging.getPixels(vk_texture_array.getImage(),
                          kFullWidth,
                          kFullHeight,
                          kLayerCount,
                          PixelFormat::kRGBA8,
                          reinterpret_cast<std::byte*>(full_get_pixels.data()),
                          full_image_size_bytes));

    // compare with ramp
    EXPECT_EQ(ramp_pixels, full_get_pixels);

    // set pixels with ramp again
    EXPECT_NO_THROW(set_pixels(staging,
                               nullptr,
                               texture_array.get(),
                               ramp_pixels,
                               full_image_size_bytes,
                               kLayerCount,
                               kFullWidth,
                               kFullHeight,
                               kFullWidth,
                               kFullHeight));

    // get pixels again
    EXPECT_NO_THROW(
        staging.getPixels(vk_texture_array.getImage(),
                          kFullWidth,
                          kFullHeight,
                          kLayerCount,
                          PixelFormat::kRGBA8,
                          reinterpret_cast<std::byte*>(full_get_pixels.data()),
                          full_image_size_bytes));

    // compare with ramp
    EXPECT_EQ(ramp_pixels, full_get_pixels);

    // set sub-region
    EXPECT_NO_THROW(set_pixels(staging,
                               nullptr,
                               texture_array.get(),
                               region_ramp_pixels,
                               full_image_size_bytes,
                               kLayerCount,
                               kRegionWidth,
                               kRegionHeight,
                               kFullWidth,
                               kFullHeight));

    // get sub-region
    EXPECT_NO_THROW(
        staging.getPixels(vk_texture_array.getImage(),
                          kRegionWidth,
                          kRegionHeight,
                          kLayerCount,
                          PixelFormat::kRGBA8,
                          reinterpret_cast<std::byte*>(region_get_pixels.data()),
                          region_image_size_bytes));

    // compare
    EXPECT_EQ(region_ramp_pixels, region_get_pixels);

    // done
    EXPECT_NO_THROW(vk_resource_mgr.destroyTexture2dArray(std::move(texture_array)));
  }
}

/*
 * Vulkan RenderPass
 */
TEST_F(VulkanDeviceContextTest, CanCreateVulkanRenderPassWithSubpasses) {
  static constexpr uint32_t tex_size = 32;
  static constexpr uint32_t samples = 4;
  for (auto& device : this->device_contexts_) {
    auto& resource_mgr = device->getResourceManager();

    resource_ptr<Texture2d> rgba_tex;
    resource_ptr<Texture2d> id1a_tex;
    resource_ptr<Texture2d> id1b_tex;
    resource_ptr<Texture2d> id2_tex;
    resource_ptr<Texture2d> depth_tex;
    resource_ptr<RenderPass> render_pass;

    ScopeGuard assert_cleanup = [&]() {
      if (render_pass) {
        resource_mgr.destroyRenderPass(std::move(render_pass));
      }
      if (rgba_tex) {
        resource_mgr.destroyTexture2d(std::move(rgba_tex));
      }
      if (id1a_tex) {
        resource_mgr.destroyTexture2d(std::move(id1a_tex));
      }
      if (id1b_tex) {
        resource_mgr.destroyTexture2d(std::move(id1b_tex));
      }
      if (id2_tex) {
        resource_mgr.destroyTexture2d(std::move(id2_tex));
      }
      if (depth_tex) {
        resource_mgr.destroyTexture2d(std::move(depth_tex));
      }
    };

    // Create textures to use as attachments
    rgba_tex = resource_mgr.createTexture2d("Test",
                                            tex_size,
                                            tex_size,
                                            PixelFormat::kRGBA8,
                                            samples,
                                            ImageUsageBits::kColorAttachmentBit);
    id1a_tex = resource_mgr.createTexture2d("Test",
                                            tex_size,
                                            tex_size,
                                            PixelFormat::kR32UI,
                                            samples,
                                            ImageUsageBits::kColorAttachmentBit);
    id1b_tex = resource_mgr.createTexture2d("Test",
                                            tex_size,
                                            tex_size,
                                            PixelFormat::kR32UI,
                                            samples,
                                            ImageUsageBits::kColorAttachmentBit);
    id2_tex = resource_mgr.createTexture2d("Test",
                                           tex_size,
                                           tex_size,
                                           PixelFormat::kR32I,
                                           samples,
                                           ImageUsageBits::kColorAttachmentBit);
    depth_tex = resource_mgr.createTexture2d("Test",
                                             tex_size,
                                             tex_size,
                                             PixelFormat::kDepth,
                                             samples,
                                             ImageUsageBits::kDepthStencilAttachmentBit);

    ASSERT_NE(rgba_tex, nullptr);
    ASSERT_NE(id1a_tex, nullptr);
    ASSERT_NE(id1b_tex, nullptr);
    ASSERT_NE(id2_tex, nullptr);
    ASSERT_NE(depth_tex, nullptr);

    AttachmentManager attachment_mgr;
    attachment_mgr.setAttachment(Framebuffer::Attachment::kColor0, rgba_tex.get());
    attachment_mgr.setAttachment(Framebuffer::Attachment::kColor1, id1a_tex.get());
    attachment_mgr.setAttachment(Framebuffer::Attachment::kColor2, id1b_tex.get());
    attachment_mgr.setAttachment(Framebuffer::Attachment::kColor3, id2_tex.get());
    attachment_mgr.setAttachment(Framebuffer::Attachment::kDepth, depth_tex.get());

    // Default RenderPass - 1 automatic subpass using all attachments
    render_pass = resource_mgr.createRenderPass("Test",
                                                attachment_mgr,
                                                gfx::RenderPass::ClearBits::kAll,
                                                ImageLayout::kUndefined,
                                                ImageLayout::kAttachment);
    ASSERT_NE(render_pass, nullptr);
    EXPECT_NO_THROW(resource_mgr.destroyRenderPass(std::move(render_pass)));
    ASSERT_EQ(render_pass, nullptr);

    // 2 subpasses. Use first subpass attachments as inputs to second subpass
    std::vector<SubpassDescriptor> subpasses(2);
    subpasses[0].attachments = {Framebuffer::Attachment::kColor0,
                                Framebuffer::Attachment::kDepth};
    subpasses[1].attachments = {Framebuffer::Attachment::kColor1,
                                Framebuffer::Attachment::kColor2,
                                Framebuffer::Attachment::kColor3};
    subpasses[1].input_attachments = {Framebuffer::Attachment::kColor0,
                                      Framebuffer::Attachment::kDepth};
    render_pass = resource_mgr.createRenderPass("Test",
                                                attachment_mgr,
                                                gfx::RenderPass::ClearBits::kNone,
                                                ImageLayout::kAttachment,
                                                ImageLayout::kAttachment,
                                                subpasses);
    ASSERT_NE(render_pass, nullptr);
    EXPECT_NO_THROW(resource_mgr.destroyRenderPass(std::move(render_pass)));
    ASSERT_EQ(render_pass, nullptr);

    // Destroy textures
    EXPECT_NO_THROW(resource_mgr.destroyTexture2d(std::move(rgba_tex)));
    EXPECT_NO_THROW(resource_mgr.destroyTexture2d(std::move(id1a_tex)));
    EXPECT_NO_THROW(resource_mgr.destroyTexture2d(std::move(id1b_tex)));
    EXPECT_NO_THROW(resource_mgr.destroyTexture2d(std::move(id2_tex)));
    EXPECT_NO_THROW(resource_mgr.destroyTexture2d(std::move(depth_tex)));
  }
}

#endif

/*
 * Death tests
 */

// Helpers for sinked_ptr tests
class SinkedPtrTestSink;
template <typename T>
using test_sinked_ptr = sinked_ptr<T, SinkedPtrTestSink>;

template <typename T>
using test_shared_sinked_ptr = shared_sinked_ptr<T>;

class SinkedPtrTestSink {
 public:
  test_sinked_ptr<int> createObject() {
    return make_sinked_ptr<int, SinkedPtrTestSink>(new int{0});
  }
  test_shared_sinked_ptr<int> createSharedObject() {
    auto ptr = createObject();
    return make_shared_sinked_ptr<int, SinkedPtrTestSink>(std::move(ptr));
  }

  void destroyObject(test_sinked_ptr<int> ptr) { unlockPtr(ptr); }
  void releaseSharedObject(test_shared_sinked_ptr<int> ptr) { unlockSharedPtr(ptr); }

 private:
  template <typename T>
  void unlockPtr(test_sinked_ptr<T>& p) {
    auto& deleter = p.get_deleter();
    ASSERT_EQ(typeid(deleter), typeid(SinkedDeleter<T, SinkedPtrTestSink>));
    deleter.allow_delete_ = true;
  }
  template <typename T>
  void unlockSharedPtr(test_shared_sinked_ptr<T>& p) {
    auto* deleter = std::get_deleter<SinkedDeleter<T, SinkedPtrTestSink>>(p);
    ASSERT_NE(nullptr, deleter);
    ASSERT_EQ(typeid(*deleter), typeid(SinkedDeleter<T, SinkedPtrTestSink>));
    deleter->allow_delete_ = true;
  }
};

TEST(SinkedPtrTests, SinkedPtrTest) {
  SinkedPtrTestSink sink;
  // first test unlock and delete
  {
    auto ptr = sink.createObject();
    sink.destroyObject(std::move(ptr));
  }
  {
    auto ptr = sink.createSharedObject();
    sink.releaseSharedObject(std::move(ptr));
  }

  LogCapture log_capture;
  static constexpr std::string_view compare_str(
      "int must be destroyed using GfxDriverTests::SinkedPtrTestSink sink");

  // Test sinked_ptr leak trap and verify correct error message
  { auto ptr = sink.createObject(); }
  EXPECT_TRUE(log_capture.contains(compare_str));

  // Test shared_sink_ptr leak trap and verify correct error message
  { auto ptr = sink.createSharedObject(); }
  EXPECT_TRUE(log_capture.contains(compare_str));
}

TYPED_TEST(TypedDeviceContextTest, ResourcePtrLeakTest) {
  constexpr uint64_t buffer_size = 1024;
  auto* device = this->device_contexts_[0].get();
  DeviceContext::ContextGuard ctx_guard(device);

  LogCapture log_capture;
  static constexpr std::string_view compare_str(
      "gfx::BufferWrapper must be destroyed using gfx::ResourceManager sink");

  {
    // Trying to delete a resource_ptr directly, must use ResourceManager sink
    auto buffer =
        device->getResourceManager().createBuffer("ResourcePtrLeakDeathTest",
                                                  {BufferType::kVertexBuffer,
                                                   buffer_size,
                                                   BufferUsageBits::kNone,
                                                   BufferAccessType::kDeviceLocal,
                                                   BufferAccessFreq::kDynamic});
    buffer = nullptr;
    EXPECT_TRUE(log_capture.contains(compare_str));
  }

  // Leaking shared_resource_ptr
  {
    auto buffer =
        device->getResourceManager().createBuffer("ResourcePtrLeakDeathTest",
                                                  {BufferType::kVertexBuffer,
                                                   buffer_size,
                                                   BufferUsageBits::kNone,
                                                   BufferAccessType::kDeviceLocal,
                                                   BufferAccessFreq::kDynamic});
    auto shared_1 = make_shared_resource_ptr(std::move(buffer));
    auto shared_2 = shared_1;
    shared_1 = nullptr;
    // use_count is still 1
  }
  EXPECT_TRUE(log_capture.contains(compare_str));

  // explicitly cleanup leaked resource so the test fixture doesn't fail the test
  device->getResourceManager().cleanupResources();
}

#if ENABLE_OPENGL_TESTS
TEST(GfxContextDeathTest, TestInvalidDriverTypeDeathTest) {
  EXPECT_DEATH(std::make_unique<GfxContext>(static_cast<DriverType>(255),
                                            std::make_unique<Library>()),
               "");
}

#ifndef NDEBUG
// The EglPlatform trap for this case is only enabled in debug builds
TEST_F(OpenGLContextDeathTest, CheckActiveGLContextDeathTest) {
  // Just grab context(0) in case of multi-gpu
  auto* glcontext = dynamic_cast<OpenGLContext*>(this->device_contexts_[0].get());
  ASSERT_NE(glcontext, nullptr);
  EXPECT_DEATH(glcontext->flush(), "");
}
#endif

#endif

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
