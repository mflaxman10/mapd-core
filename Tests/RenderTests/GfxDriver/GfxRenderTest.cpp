#include "Tests/RenderTests/GfxDriver/GfxDriverTestFixtures.h"

#include <memory>
#include <string>

#include "GfxDriver/Drivers/Vulkan/VulkanPlatform.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/Resources/BufferLayout.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "GfxDriver/Resources/ShaderStorageBuffer.h"
#include "GfxDriver/Resources/Texture2d.h"
#include "GfxDriver/Resources/VertexBuffer.h"
#include "GfxDriver/ShaderCompiler/Library.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "Tests/RenderTests/Utils/AttachmentUtils.h"
#include "Tests/RenderTests/Utils/ImageUtils.h"
#include "Tests/RenderTests/Utils/MeshUtils.h"

/**
 * GfxRenderTests
 *
 * - Golden image tests
 *   control via g_image_operation
 *   Compare renders to golden images using ImageOperation::kCompare
 *   Update golden images using ImageOperation::kWrite
 *   Set to kDoNothing if you don't want any image operations
 *
 *   !!! Must only be committed with ImageOperation::kCompare !!!
 *
 * - Shader files can be added using the ShaderManifest.json file
 *   in the path specified by g_shaders_path
 *
 * */
namespace GfxDriverTests {

enum class ImageOperation { kDoNothing, kWrite, kCompare };
static constexpr ImageOperation g_image_operation = ImageOperation::kCompare;

// Render dimensions for all tests (golden images 320x240)
static constexpr uint32_t render_width = 320;
static constexpr uint32_t render_height = 240;

// File paths
namespace {
static std::string g_golden_images_path(std::string(RENDER_TESTS_PATH) +
                                        "GfxDriver/golden_images/");
static std::string g_shaders_path(std::string(RENDER_TESTS_PATH) + "GfxDriver/shaders/");
}  // namespace

//
// GfxRenderTestShaderLibrary
//
class GfxRenderTestShaderLibrary {
 public:
  static void init(Library& library) {
    library.addFromManifestFile("ShaderManifest.json", g_shaders_path);
  }
};

//
// RenderTestBase fixture template
//
template <typename GTEST_BASE,
          typename DRIVER_TYPE,
          typename SHADER_LIBRARY = GfxRenderTestShaderLibrary>
class RenderTestBase : public DeviceContextTest<GTEST_BASE, DRIVER_TYPE, SHADER_LIBRARY> {
 protected:
  using Base = DeviceContextTest<GTEST_BASE, DRIVER_TYPE, SHADER_LIBRARY>;

  void SetUp() override { Base::SetUp(); }
  void TearDown() override { Base::TearDown(); }

  static void doImageOperation(Framebuffer& framebuffer,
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
  static void doImageOperation(const std::vector<uint8_t>& pixels,
                               const uint32_t width,
                               const uint32_t height,
                               const std::string& filename_base) {
    if constexpr (g_image_operation == ImageOperation::kWrite) {
      write_png_image(
          pixels, width, height, g_golden_images_path + filename_base + ".png");
    } else if (g_image_operation == ImageOperation::kCompare) {
      compare_to_png_image(
          pixels, width, height, g_golden_images_path + filename_base + ".png");
    }
  }
};

#define USE_TYPED_TEST 1

#if USE_TYPED_TEST
template <typename DRIVER_TYPE>
using TypedRenderTest =
    RenderTestBase<::testing::Test, DRIVER_TYPE, GfxRenderTestShaderLibrary>;
TYPED_TEST_SUITE(TypedRenderTest, DriverTypes);
#ifdef HAVE_VULKAN
using VulkanRenderTest = RenderTestBase<::testing::Test, VulkanDriver>;
#endif
#else
using RenderTest = RenderTestBase<::testing::Test, VulkanDriver>;
#endif

//
// Draw Fullscreen Triangle
//
#if USE_TYPED_TEST
TYPED_TEST(TypedRenderTest, DrawFullscreenTriangle) {
#else
TEST_F(RenderTest, DrawFullscreenTriangle) {
#endif
  // begin_renderdoc_vulkan_capture();
  auto& device = *this->device_contexts_[0];
  DeviceContext::ContextGuard ctx_guard(&device, false);

  // Generate spirv
  auto caches = this->gfx_context_->getShaderManager().createCacheVectorFromTemplate(
      {{"RenderTests/fullScreenTriangle.vert"}, {"RenderTests/drawFullScreenTest.frag"}});
  ASSERT_NE(caches.size(), size_t{0});
  ASSERT_NE(caches[0]->getSpirv().size(), size_t{0});
  ASSERT_NE(caches[1]->getSpirv().size(), size_t{0});

  auto& resource_mgr = device.getResourceManager();

  // material
  auto material = resource_mgr.createMaterial("Test", caches);
  ASSERT_NE(material, nullptr);
  std::array<float, 2> dimensions{static_cast<float>(render_width),
                                  static_cast<float>(render_height)};
  material->setUniformAttribute("imageSize", dimensions);
  material->setUniformAttribute("invertY", 0);

  material->updateDescriptorSets();

  // attachment manager and textures
  auto [attachment_mgr, textures] =
      build_attachments(resource_mgr,
                        render_width,
                        render_height,
                        {{PixelFormat::kRGBA8, Framebuffer::Attachment::kColor0}});

  // renderpass and framebuffer
  auto render_pass = resource_mgr.createRenderPass("Test",
                                                   attachment_mgr,
                                                   gfx::RenderPass::ClearBits::kAll,
                                                   ImageLayout::kUndefined,
                                                   ImageLayout::kAttachment);
  ASSERT_NE(render_pass, nullptr);
  auto framebuffer = resource_mgr.createFramebuffer(
      "Test", *render_pass, attachment_mgr, render_width, render_height, 1u);
  ASSERT_NE(framebuffer, nullptr);

  // pipeline
  PipelineDescriptor pipeline_desc;
  auto pipeline = resource_mgr.createPipeline("Test", &pipeline_desc, material.get());
  pipeline->create(*render_pass);

  // render via command list
  device.getCommandExecutor().setRenderArea(0, 0, render_width, render_height);
  auto& cmd_list = device.getCommandList();
  cmd_list.beginRenderPass(*render_pass, *framebuffer)
      .drawFullscreen(*pipeline)
      .endRenderPass()
      .flush();

  // Image operation (golden-image compare)
  this->doImageOperation(
      *framebuffer, Framebuffer::Attachment::kColor0, "draw_fullscreen_test");

  // destroy resources
  resource_mgr.destroyPipeline(std::move(pipeline));
  material = nullptr;
  resource_mgr.destroyFramebuffer(std::move(framebuffer));
  for (auto& texture : textures) {
    resource_mgr.destroyTexture2d(std::move(texture));
  }
  resource_mgr.destroyRenderPass(std::move(render_pass));
  // end_renderdoc_vulkan_capture();
}

//
// Draw One Triangle
//
#if USE_TYPED_TEST
TYPED_TEST(TypedRenderTest, DrawOneTriangle) {
#else
TEST_F(RenderTest, DrawOneTriangle) {
#endif
  // begin_renderdoc_vulkan_capture();
  auto& device = *this->device_contexts_[0];
  DeviceContext::ContextGuard ctx_guard(&device, false);

  // Generate spirv
  auto caches = this->gfx_context_->getShaderManager().createCacheVectorFromTemplate(
      {{"RenderTests/drawOneTriangleTest.vert"},
       {"RenderTests/drawOneTriangleTest.frag"}});
  ASSERT_NE(caches.size(), size_t{0});
  ASSERT_NE(caches[0]->getSpirv().size(), size_t{0});
  ASSERT_NE(caches[1]->getSpirv().size(), size_t{0});

  auto& resource_mgr = device.getResourceManager();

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
                                                   gfx::RenderPass::ClearBits::kAll,
                                                   ImageLayout::kUndefined,
                                                   ImageLayout::kAttachment);
  ASSERT_NE(render_pass, nullptr);
  auto framebuffer = resource_mgr.createFramebuffer(
      "Test", *render_pass, attachment_mgr, render_width, render_height, 1u);
  ASSERT_NE(framebuffer, nullptr);

  // vertex buffer, layout, and attr map
  auto vertex_buffer_wrapper =
      resource_mgr.createBuffer("Test",
                                {BufferType::kVertexBuffer,
                                 0,
                                 // because we'll be using the createWithLayout() method,
                                 // we need usage set to TransferDestBit.
                                 BufferUsageBits::kTransferDestBit,
                                 BufferAccessType::kDeviceLocal,
                                 BufferAccessFreq::kDynamic});
  ASSERT_NE(vertex_buffer_wrapper, nullptr);

  auto buffer_layout = std::make_shared<InterleavedBufferLayout>();
  ASSERT_NE(buffer_layout, nullptr);
  buffer_layout->addAttribute("in_position", BufferAttrType::kVec2f);
  buffer_layout->addAttribute("in_color", BufferAttrType::kVec3f);

  // clang-format off
  std::array<float, 15> vertex_data{-0.5f,  0.5f,  1.0f, 0.0f, 0.0f,
                                     0.0f, -0.5f,  0.0f, 1.0f, 0.0f,
                                     0.5f,  0.5f,  0.0f, 0.0f, 1.0f};
  // clang-format on

  auto* vertex_buffer = static_cast<VertexBuffer*>(vertex_buffer_wrapper.get());
  vertex_buffer->createWithLayout(
      vertex_data.data(), vertex_data.size() * sizeof(float), buffer_layout);

  PrimitiveAssemblyAttrInfo attr_info{
      {vertex_buffer, buffer_layout},
      {{"in_position", "in_position"}, {"in_color", "in_color"}}};

  // pipeline
  auto primitive_assembly = resource_mgr.createPrimitiveAssembly(
      "Test", PrimitiveTopology::kTriangleList, *material, attr_info);
  PipelineDescriptor pipeline_desc;
  auto pipeline = resource_mgr.createPipeline(
      "Test", &pipeline_desc, material.get(), primitive_assembly.get());

  pipeline->create(*render_pass);

  // render via command list
  device.getCommandExecutor().setRenderArea(0, 0, render_width, render_height);
  auto& cmd_list = device.getCommandList();
  cmd_list.beginRenderPass(*render_pass, *framebuffer)
      .drawVertices(*pipeline, *vertex_buffer, 3)
      .endRenderPass()
      .flush();

  // Image operation (golden-image compare)
  this->doImageOperation(
      *framebuffer, Framebuffer::Attachment::kColor0, "draw_one_triangle_test");

  // destroy resources
  resource_mgr.destroyPipeline(std::move(pipeline));
  material = nullptr;
  resource_mgr.destroyBuffer(std::move(vertex_buffer_wrapper));
  resource_mgr.destroyFramebuffer(std::move(framebuffer));
  for (auto& texture : textures) {
    resource_mgr.destroyTexture2d(std::move(texture));
  }
  resource_mgr.destroyRenderPass(std::move(render_pass));
  // end_renderdoc_vulkan_capture();
}

//
// Push constant test
//
#if USE_TYPED_TEST
TYPED_TEST(TypedRenderTest, PushConstantTest) {
#else
TEST_F(RenderTest, PushConstantTest) {
#endif
  // begin_renderdoc_vulkan_capture();
  auto& device = *this->device_contexts_[0];
  DeviceContext::ContextGuard ctx_guard(&device, false);

  // Generate spirv
  auto caches = this->gfx_context_->getShaderManager().createCacheVectorFromTemplate(
      {{"RenderTests/pushConstantTest.vert"}, {"RenderTests/pushConstantTest.frag"}});
  ASSERT_NE(caches.size(), size_t{0});
  ASSERT_NE(caches[0]->getSpirv().size(), size_t{0});
  ASSERT_NE(caches[1]->getSpirv().size(), size_t{0});

  auto& resource_mgr = device.getResourceManager();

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
                                                   gfx::RenderPass::ClearBits::kAll,
                                                   ImageLayout::kUndefined,
                                                   ImageLayout::kAttachment);
  ASSERT_NE(render_pass, nullptr);
  auto framebuffer = resource_mgr.createFramebuffer(
      "Test", *render_pass, attachment_mgr, render_width, render_height, 1u);
  ASSERT_NE(framebuffer, nullptr);

  // vertex buffer, layout, and attr map
  auto vertex_buffer_wrapper =
      resource_mgr.createBuffer("Test",
                                {BufferType::kVertexBuffer,
                                 0,
                                 // because we'll be using the createWithLayout()
                                 // method, we need usage set to TransferDestBit.
                                 BufferUsageBits::kTransferDestBit,
                                 BufferAccessType::kDeviceLocal,
                                 BufferAccessFreq::kDynamic});
  ASSERT_NE(vertex_buffer_wrapper, nullptr);

  auto buffer_layout = std::make_shared<InterleavedBufferLayout>();
  ASSERT_NE(buffer_layout, nullptr);
  buffer_layout->addAttribute("in_position", BufferAttrType::kVec2f);

  constexpr float triangle_size = 0.1f;
  std::array<float, 6> vertex_data{
      -triangle_size, triangle_size, 0.0f, -triangle_size, triangle_size, triangle_size};

  auto* vertex_buffer = static_cast<VertexBuffer*>(vertex_buffer_wrapper.get());
  vertex_buffer->createWithLayout(
      vertex_data.data(), vertex_data.size() * sizeof(float), buffer_layout);

  PrimitiveAssemblyAttrInfo attr_info{{vertex_buffer, buffer_layout},
                                      {{"in_position", "in_position"}}};

  // pipeline
  auto primitive_assembly = resource_mgr.createPrimitiveAssembly(
      "Test", PrimitiveTopology::kTriangleList, *material, attr_info);
  PipelineDescriptor pipeline_desc;
  pipeline_desc.insertPushConstantRange(ShaderStage::kVertex, 0, sizeof(uint32_t));
  auto pipeline = resource_mgr.createPipeline(
      "Test", &pipeline_desc, material.get(), primitive_assembly.get());

  pipeline->create(*render_pass);

  // render via command list
  device.getCommandExecutor().setRenderArea(0, 0, render_width, render_height);
  auto& cmd_list = device.getCommandList();
  cmd_list.beginRenderPass(*render_pass, *framebuffer);
  for (uint32_t i = 0; i < 5; ++i) {
    cmd_list.setPushConstantUInt32(*pipeline, "index", ShaderStage::kVertex, i);
    cmd_list.drawVertices(*pipeline, *vertex_buffer, 3);
  }
  cmd_list.endRenderPass().flush();

  // Image operation (golden-image compare)
  this->doImageOperation(
      *framebuffer, Framebuffer::Attachment::kColor0, "push_constant_test");

  // destroy resources
  resource_mgr.destroyPipeline(std::move(pipeline));
  material = nullptr;
  resource_mgr.destroyBuffer(std::move(vertex_buffer_wrapper));
  resource_mgr.destroyFramebuffer(std::move(framebuffer));
  for (auto& texture : textures) {
    resource_mgr.destroyTexture2d(std::move(texture));
  }
  resource_mgr.destroyRenderPass(std::move(render_pass));
  // end_renderdoc_vulkan_capture();
}

//
// Depth test
//
#if USE_TYPED_TEST
TYPED_TEST(TypedRenderTest, DepthTest) {
#else
TEST_F(RenderTest, DepthTest) {
#endif
  // begin_renderdoc_vulkan_capture();
  auto& device = *this->device_contexts_[0];
  DeviceContext::ContextGuard ctx_guard(&device, false);

  // Generate spirv
  auto caches = this->gfx_context_->getShaderManager().createCacheVectorFromTemplate(
      {{"RenderTests/depthTest.vert"}, {"RenderTests/depthTest.frag"}});
  ASSERT_NE(caches.size(), size_t{0});
  ASSERT_NE(caches[0]->getSpirv().size(), size_t{0});
  ASSERT_NE(caches[1]->getSpirv().size(), size_t{0});

  auto& resource_mgr = device.getResourceManager();

  // material
  auto material = resource_mgr.createMaterial("Test", caches);
  ASSERT_NE(material, nullptr);

  // attachment manager and textures
  auto [attachment_mgr, textures] =
      build_attachments(resource_mgr,
                        render_width,
                        render_height,
                        {{PixelFormat::kRGBA8, Framebuffer::Attachment::kColor0},
                         {PixelFormat::kDepth, Framebuffer::Attachment::kDepth}});

  // renderpass and framebuffer
  auto render_pass_initial =
      resource_mgr.createRenderPass("Test",
                                    attachment_mgr,
                                    gfx::RenderPass::ClearBits::kAll,
                                    ImageLayout::kUndefined,
                                    ImageLayout::kAttachment);
  auto render_pass_clear_depth = resource_mgr.createRenderPass(
      "Test", attachment_mgr, gfx::RenderPass::ClearBits::kDepth);

  auto render_pass = resource_mgr.createRenderPass("Test", attachment_mgr);

  ASSERT_NE(render_pass, nullptr);
  auto framebuffer = resource_mgr.createFramebuffer(
      "Test", *render_pass, attachment_mgr, render_width, render_height, 1u);
  ASSERT_NE(framebuffer, nullptr);

  auto mesh = build_uv_sphere(40, 20);
  auto [buffer_layout, vertex_buffer_wrapper, index_buffer_wrapper] =
      mesh.buildResources(resource_mgr);

  auto* vertex_buffer = static_cast<VertexBuffer*>(vertex_buffer_wrapper.get());
  auto* index_buffer = static_cast<IndexBuffer*>(index_buffer_wrapper.get());

  PrimitiveAssemblyAttrInfo attr_info = {{vertex_buffer, buffer_layout},
                                         {{"in_position", "in_position"}}};

  // pipeline
  auto primitive_assembly = resource_mgr.createPrimitiveAssembly(
      "Test", PrimitiveTopology::kTriangleList, *material, attr_info, index_buffer);
  PipelineDescriptor pipeline_desc;
  pipeline_desc.setEnableDepthTest(true);
  auto pipeline = resource_mgr.createPipeline(
      "Test", &pipeline_desc, material.get(), primitive_assembly.get());

  pipeline->create(*render_pass);

  // static uniforms
  mat4x4 view_tm;
  view_tm.perspective(render_width, render_height, 50.0f, 0.01f, 6.0f);
  material->setUniformAttribute("scale", 0.35f);
  material->setUniformAttribute("viewTM", view_tm);

  material->updateDescriptorSets();

  enum class ClearControlFlags { kNone, kInitial, kDepthAttachment };

  // draw lambdas to repeat draw
  device.getCommandExecutor().setRenderArea(0, 0, render_width, render_height);
  auto& cmd_list = device.getCommandList();

  // Draw a single sphere
  auto draw_sphere = [&](float x, float y, float z, ClearControlFlags clear_flag) {
    material->setUniformAttribute("translate", std::array<float, 3>{x, y, z});

    RenderPass* pass_to_use;
    switch (clear_flag) {
      case ClearControlFlags::kNone:
        // Don't clear anything. used for all but the first sphere in a group
        pass_to_use = render_pass.get();
        break;
      case ClearControlFlags::kInitial:
        // First renderpass of the image. Handles layout transition and clears
        // everything
        pass_to_use = render_pass_initial.get();
        break;
      case ClearControlFlags::kDepthAttachment:
        // Only clear the depth attachment
        pass_to_use = render_pass_clear_depth.get();
        break;
    }

    cmd_list.beginRenderPass(*pass_to_use, *framebuffer);

    cmd_list
        .drawIndexed(*pipeline, *vertex_buffer, *index_buffer, mesh.numIndices(), 0, 1, 0)
        .endRenderPass()
        .flush();
  };

  // Draw set of spheres, translated along x and z (front to back). This will only
  // render properly with depth clipping
  auto draw_spheres = [&](ClearControlFlags my_clear_flag) {
    float x = -0.8f;
    float z = -2.0f;
    for (int i = 0; i < 7; ++i, x += 0.4f, z -= 0.25f) {
      // only perform clearing operation on the first sphere drawn
      draw_sphere(x, 0.0f, z, (i == 0) ? my_clear_flag : ClearControlFlags::kNone);
    }
  };

  // draw first set, transitions attachments and clears
  draw_spheres(ClearControlFlags::kInitial);

  // draw smaller spheres at same locations, clearing depth using RenderPass::ClearBits
  // in beginRenderPass. Spheres will be culled if depth is not cleared
  material->setUniformAttribute("scale", 0.1f);
  draw_spheres(ClearControlFlags::kDepthAttachment);

  this->doImageOperation(*framebuffer, Framebuffer::Attachment::kColor0, "depth_test");

  // destroy resources
  resource_mgr.destroyPipeline(std::move(pipeline));
  material = nullptr;
  resource_mgr.destroyBuffer(std::move(vertex_buffer_wrapper));
  resource_mgr.destroyBuffer(std::move(index_buffer_wrapper));
  resource_mgr.destroyFramebuffer(std::move(framebuffer));
  for (auto& texture : textures) {
    resource_mgr.destroyTexture2d(std::move(texture));
  }
  resource_mgr.destroyRenderPass(std::move(render_pass));
  resource_mgr.destroyRenderPass(std::move(render_pass_initial));
  resource_mgr.destroyRenderPass(std::move(render_pass_clear_depth));
  // end_renderdoc_vulkan_capture();
}

//
// Compute Test (Vulkan only)
//
#ifdef HAVE_VULKAN
TEST_F(VulkanRenderTest, ComputeTest) {
  auto& device = *this->device_contexts_[0];
  DeviceContext::ContextGuard ctx_guard(&device, false);

  // shader
  auto caches = this->gfx_context_->getShaderManager().createCacheVectorFromTemplate(
      {{"RenderTests/computeTest.comp"}});
  ASSERT_NE(caches.size(), size_t{0});
  ASSERT_NE(caches[0]->getSpirv().size(), size_t{0});

  auto& resource_mgr = device.getResourceManager();

  // material
  auto material = resource_mgr.createMaterial("Test", caches);
  ASSERT_NE(material, nullptr);

  // pipeline
  auto pipeline = resource_mgr.createComputePipeline("Test", material.get());
  pipeline->create();

  constexpr uint32_t kWidth = 3200;
  constexpr uint32_t kHeight = 2400;
  constexpr uint32_t kWorkgroupSize = 32;
  constexpr uint32_t kNumPixels = kWidth * kHeight;
  constexpr uint64_t kBufferSize = kNumPixels * 4 * sizeof(float);

  // create a directly-host-visible SSBO
  auto ssbo = resource_mgr.createHostVisibleBuffer(
      "Test", {BufferType::kShaderStorageBuffer, kBufferSize});
  ASSERT_NE(ssbo, nullptr);
  auto const& ssbo_buffer =
      static_cast<const ShaderStorageBuffer&>(ssbo->getSourceBufferWrapper());

  // bind it to the material
  material->bindShaderStorageBufferToBlock("buf", &ssbo_buffer);

  // prepare material for work
  material->updateDescriptorSets();

  // run
  device.getCommandList()
      .dispatchCompute(*pipeline, kWidth / kWorkgroupSize, kHeight / kWorkgroupSize, 1u)
      .flush();

  // read back (converting from raw float[4] to RGBA8)
  float* float_image{nullptr};
  ssbo->map((void**)&float_image);
  EXPECT_NE(nullptr, float_image);
  std::vector<uint8_t> byte_image(kNumPixels * 4);
  for (uint32_t i = 0; i < kNumPixels * 4; i++) {
    byte_image[i] = *float_image++ * 255;
  }
  ssbo->unmap();

  // Image operation (golden-image compare)
  this->doImageOperation(byte_image, kWidth, kHeight, "compute_test");

  // destroy resources
  resource_mgr.destroyPipeline(std::move(pipeline));
  resource_mgr.destroyHostVisibleBuffer(std::move(ssbo));
  material = nullptr;
}
#endif  // HAVE_VULKAN

}  // namespace GfxDriverTests
