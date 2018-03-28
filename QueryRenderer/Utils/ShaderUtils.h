#ifndef QUERYRENDERER_UTILS_SHADERUTILS_H_
#define QUERYRENDERER_UTILS_SHADERUTILS_H_

#include "../Marks/Types.h"
#include <boost/algorithm/string/replace.hpp>
#include <boost/algorithm/string/regex.hpp>
#include <Rendering/Renderer/GL/GLRenderer.h>
#include <Rendering/Renderer/GL/Resources/Types.h>

#define QUERYRENDERER_UTILS_ENABLE_HOTLOAD_SHADERS 0

namespace QueryRenderer {

struct ShaderUtils {
  typedef std::string::iterator str_itr;
  typedef boost::iterator_range<str_itr> str_itr_range;

  static str_itr_range getGLSLFunctionBounds(std::string& codeStr,
                                             const std::string& funcName,
                                             const bool inclFuncSignature = true);
  static void setRenderPropertyTypeInShaderSrc(const BaseRenderProperty& prop, std::string& shaderSrc);
  static void setRenderPropertyAttrTypeInShaderSrc(const BaseRenderProperty& prop,
                                                   std::string& shaderSrc,
                                                   bool isUniform);
  static std::string addShaderExtensionAndPreprocessorInfo(const std::string& shaderSrc);

  enum class ViewportBindMode { All, HeightWidth, Position };
  static void bindViewportToShader(const Rendering::GL::GLRenderer* renderer,
                                   const Rendering::GL::Resources::GLShaderShPtr& shaderPtr,
                                   const ViewportBindMode bindPosition);

#if QUERYRENDERER_UTILS_ENABLE_HOTLOAD_SHADERS
  static void loadShaderSrcFromFile(const std::string& filename, std::string& shaderSrc);
#endif
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_UTILS_SHADERUTILS_H_
