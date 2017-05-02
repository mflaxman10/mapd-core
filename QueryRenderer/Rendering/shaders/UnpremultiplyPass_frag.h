#ifndef QUERYRENDERER_UNPREMULTIPLYPASSFRAG_H_
#define QUERYRENDERER_UNPREMULTIPLYPASSFRAG_H_

#include <string>

namespace QueryRenderer {
struct UnpremultiplyPass_frag {
  static const std::string source;
};

const std::string UnpremultiplyPass_frag::source =
    "// FRAGMENT SHADER\n"
    "#version 450 core\n"
    "\n"
    "layout(location = 0) out vec4 outColor;\n"
    "\n"
    "uniform sampler2D colorTex;\n"
    "\n"
    "void main() {\n"
    "  vec4 inColor = texelFetch(colorTex, ivec2(gl_FragCoord.xy), 0);\n"
    "  if (inColor.a > 0.0 && inColor.a < 1.0) {\n"
    "    inColor.rgb /= inColor.a;\n"
    "  }\n"
    "  outColor = inColor;\n"
    "}\n";
}  // namespace QueryRenderer

#endif  // QUERYRENDERER_UNPREMULTIPLYPASSFRAG_H_
