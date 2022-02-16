#include "Tests/RenderTests/GfxWSI/WSIAppBase.h"

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/DriverInstance.h"
#include "GfxDriver/GfxContext.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/ShaderCompiler/Library.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "GfxDriver/WSI/WindowSystemIntegration.h"
#include "Logger/Logger.h"
#include "Tests/RenderTests/Utils/AttachmentUtils.h"

#include <iostream>

using namespace gfx;

class WSITestApp : public WSIAppBase {
 public:
  ~WSITestApp() override = default;

  std::string_view getAppName() const override { return "WSI Test"; }

  void shaderLibraryInit(Library& library) override {
    library.addFromManifestFile("ShaderManifest.json",
                                std::string(RENDER_TESTS_PATH) + "GfxDriver/shaders/");
  }

  void appInit() override {
    // Generate spirv
    auto caches = this->gfx_context_->getShaderManager().createCacheVectorFromTemplate(
        {{"DriverTests/fullScreenTriangle.vert"},
         {"RenderTests/drawFullScreenTest.frag"}});
    CHECK_NE(caches.size(), 0u);
    CHECK_NE(caches[0]->getSpirv().size(), 0u);
    CHECK_NE(caches[1]->getSpirv().size(), 0u);

    auto& resource_mgr = device_->getResourceManager();

    // material
    material_ = resource_mgr.createMaterial("Test", caches);
    CHECK(material_.get());
    material_->updateDescriptorSets();

    // attachment manager and textures
    auto color_format = wsi_->getWindowPixelFormat();
    render_targets_ =
        build_attachments(resource_mgr,
                          window_width,
                          window_height,
                          {{color_format, Framebuffer::Attachment::kColor0}});

    // renderpass and framebuffer
    render_pass_ =
        resource_mgr.createRenderPass("Test",
                                      render_targets_.attachment_mgr.getLayout(),
                                      gfx::RenderPass::ClearBits::kAll,
                                      ImageLayout::kUndefined,
                                      ImageLayout::kAttachment);
    CHECK(render_pass_.get());
    framebuffer_ = resource_mgr.createFramebuffer("Test",
                                                  *render_pass_,
                                                  render_targets_.attachment_mgr,
                                                  window_width,
                                                  window_height,
                                                  1u);
    CHECK(framebuffer_.get());

    // pipeline
    PipelineDescriptor pipeline_desc;
    pipeline_ = resource_mgr.createPipeline("Test", &pipeline_desc, material_.get());
    pipeline_->create(*render_pass_);

    updateWindowSize(window_width, window_height);
  }

  void render() override {
    // Draw gradient
    auto& cmd_list = device_->getCommandList();
    cmd_list.beginRenderPass(*render_pass_, *framebuffer_)
        .drawFullscreen(*pipeline_)
        .endRenderPass()
        .flush("Draw");

    // Copy to swapchain and present
    wsi_->copyAndPresentTexture(*render_targets_.textures[0]);
  }

  void appShutdown() {
    auto& resource_mgr = device_->getResourceManager();
    resource_mgr.destroyPipeline(std::move(pipeline_));
    material_ = nullptr;
    resource_mgr.destroyFramebuffer(std::move(framebuffer_));
    for (auto& texture : render_targets_.textures) {
      resource_mgr.destroyTexture(std::move(texture));
    }
    resource_mgr.destroyRenderPass(std::move(render_pass_));
  }

  void appNotify_WindowResize(uint32_t width, uint32_t height) override {
    framebuffer_->resize(width, height);
    updateWindowSize(width, height);
  }

  void appNotify_KeyboardAction(WSIKeyboardKey key,
                                const char* key_name,
                                WSIKeyboardAction action,
                                WSIKeyboardModBits mod_bits) override {
    if (key == WSIKeyboardKey::kUnknown) {
      std::cout << "Key: Unknown";
    } else if (key_name) {
      std::cout << "Key: '" << key_name << "'";
    } else {
      std::cout << "WSI code: " << static_cast<int>(key);
    }
    std::cout << "  action: " << action << "  mods: " << mod_bits << std::endl;
  }

  void appNotify_MouseButton(WSIMouseButton button,
                             WSIMouseAction action,
                             WSIKeyboardModBits mod_bits) override {
    std::cout << "Button: " << button << "  action: " << action << "  mods: " << mod_bits
              << std::endl;
  }

  void appNotify_CursorPos(double x, double y) override {
    // This is VERY chatty
    // std::cout << "Cursor (" << x << ", " << y << ")" << std::endl;
  }

 private:
  // Test resources
  resource_ptr<RenderPass> render_pass_;
  resource_ptr<Framebuffer> framebuffer_;
  resource_ptr<Pipeline> pipeline_;
  std::unique_ptr<Material> material_;
  RenderTargetReturn render_targets_;

  void updateWindowSize(uint32_t width, uint32_t height) {
    std::array<float, 2> dimensions{static_cast<float>(window_width),
                                    static_cast<float>(window_height)};
    material_->setUniformAttribute("imageSize", dimensions);
    material_->setUniformAttribute("invertY", 0);

    device_->getCommandExecutor().setDefaultViewportAndRenderArea(
        0, 0, window_width, window_height);
  }
};

// TODO: main abstraction
int main(int argc, char* argv[]) {
  logger::LogOptions log_options(argv[0]);
  log_options.severity_clog_ = logger::Severity::INFO;
  log_options.max_files_ = 0;  // stderr only by default
  log_options.set_options();
  logger::init(log_options);

  auto app = std::make_unique<WSITestApp>();
  if (!app->run()) {
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
