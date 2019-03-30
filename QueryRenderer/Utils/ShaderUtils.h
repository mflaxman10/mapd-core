#ifndef QUERYRENDERER_UTILS_SHADERUTILS_H_
#define QUERYRENDERER_UTILS_SHADERUTILS_H_

#include <GfxDriver/Drivers/GL/Resources/Types.h>
#include <GfxDriver/Drivers/GL/Types.h>
#include <boost/algorithm/string/regex.hpp>
#include <boost/algorithm/string/replace.hpp>
#include "../Marks/Types.h"

namespace QueryRenderer {

struct ShaderUtils {
  using str_itr = std::string::iterator;
  using str_itr_range = boost::iterator_range<str_itr>;

  static str_itr_range getGLSLFunctionBounds(std::string& codeStr,
                                             const std::string& funcName,
                                             const bool inclFuncSignature = true);
  static void setRenderPropertyTypeInShaderSrc(const BaseRenderProperty& prop,
                                               std::string& shaderSrc);
  static void setRenderPropertyAttrTypeInShaderSrc(const BaseRenderProperty& prop,
                                                   std::string& shaderSrc,
                                                   bool isUniform);

  enum class ViewportBindMode { All, HeightWidth, Position };
  static void bindViewportToShader(const GfxDriver::GL::OpenGLContext* glContext,
                                   const GfxDriver::GL::GLShaderShPtr& shaderPtr,
                                   const ViewportBindMode bindPosition);
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_UTILS_SHADERUTILS_H_
