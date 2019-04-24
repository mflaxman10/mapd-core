#ifndef GFXDRIVER_SHADERCOMPILER_TSHADER_IMPL_H_
#define GFXDRIVER_SHADERCOMPILER_TSHADER_IMPL_H_

#include <glslang/Public/ShaderLang.h>

#include "Types.h"

namespace GfxDriver {

class TShaderImpl : public glslang::TShader {
 public:
  explicit TShaderImpl(EShLanguage language) : TShader(language) {}
  ~TShaderImpl() override {}

  void rebindCalls(const SubroutineMap& callRebindMap);
};

}  // namespace GfxDriver

#endif  // GFXDRIVER_SHADERCOMPILER_TSHADER_IMPL_H_