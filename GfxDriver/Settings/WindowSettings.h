#ifndef GFXDRIVER_SETTINGS_WINDOWSETTINGS_H_
#define GFXDRIVER_SETTINGS_WINDOWSETTINGS_H_

#include "../Objects/Viewport.h"
#include "BaseSettings.h"
#include "Types.h"

namespace GfxDriver {

namespace Settings {

class WindowSettings : public BaseSettings {
 public:
  WindowSettings();
  WindowSettings(const WindowSettings& windowSettings);

  ~WindowSettings() override;

  WindowSettings& operator=(const WindowSettings& rhs);
  bool operator==(const WindowSettings& rhs) const;

  bool isCompatible(const RendererSettings& rendererSettings) const;

  /**
   * Viewport-related funcs.
   */
  Objects::Viewport getViewport() const;  // A copy of the settings' viewport
  void setViewport(int32_t x, int32_t y, int32_t w, int32_t h);
  void setViewport(const Objects::Viewport& viewport);

  std::string getName() const;

  /**
   * Helper funcs
   */
  // static bool isIntConstant(int32_t val);

  static int32_t getViewportSetting(const WindowSettings& settings,
                                    IntSetting viewportSetting,
                                    int32_t defaultVal);

  // friend class Window;

 private:
  Objects::Viewport _viewport;

  void _postSetIntSetting(const std::string& setting, int32_t val) final;
};

}  // namespace Settings

}  // namespace GfxDriver

#endif  // GFXDRIVER_SETTINGS_WINDOWSETTINGS_H_
