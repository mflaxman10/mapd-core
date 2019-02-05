#ifndef GFXDRIVER_SETTINGS_RENDERERSETTINGS_H_
#define GFXDRIVER_SETTINGS_RENDERERSETTINGS_H_

#include "BaseSettings.h"
#include "Types.h"

namespace GfxDriver {

namespace Settings {

class RendererSettings : public BaseSettings {
 public:
  RendererSettings();
  RendererSettings(const RendererSettings& rendererSettings);
  RendererSettings(const WindowSettings& windowSettings);
  ~RendererSettings() override;

  RendererSettings& operator=(const RendererSettings& rhs);
  bool operator==(const RendererSettings& rhs) const;

  bool isCompatible(const WindowSettings& rhs) const;

  // friend class Window;
};

}  // namespace Settings

}  // namespace GfxDriver

#endif  // GFXDRIVER_SETTINGS_RENDERERSETTINGS_H_
