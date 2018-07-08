#ifndef RENDERING_RENDERERFACTORY_H_
#define RENDERING_RENDERERFACTORY_H_

#include "Types.h"
#include "Settings/Types.h"
#include "ShaderCompiler/Types.h"
#include <string>
#include <thread>
#include <utility>

namespace Rendering {

/**
 * An abstract interface for windowing toolkits.
 *
 * This class is intended to be overwritten per system windowing library
 * to initialize the windowing system and create system-specific windows.
 *
 */
class BaseRendererFactoryImpl {
 public:
  virtual ~BaseRendererFactoryImpl() {}

 protected:
  BaseRendererFactoryImpl() = default;  

  virtual std::string getName() const = 0;
  virtual size_t getNumGpus() const { return 0; }
  virtual size_t getNumGpus(const Settings::WindowSettings& settings) const { return 0; }

  virtual WindowShPtr createWindow(const Settings::WindowSettings& settings) = 0;
  virtual RendererShPtr createRenderer(const Settings::RendererSettings& settings) = 0;

 private:
  friend class RendererFactory;
};

class RendererFactory {
 public:
  RendererFactory();
  ~RendererFactory();

  size_t getNumGpus() const;
  size_t getNumGpus(const Settings::WindowSettings& settings) const;

  RendererShPtr createRenderer(const Settings::WindowSettings& windowSettings, 
                               const Settings::RendererSettings& rendererSettings,
                               ShaderCompiler::LibraryShPtr shaderLibrary);

 private:
  static const std::thread::id _mainThread;
  std::unique_ptr<BaseRendererFactoryImpl> _implPtr;
};

}  // namespace Rendering

#endif  // RENDERING_RENDERERFACTORY_H_
