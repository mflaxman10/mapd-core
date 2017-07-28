/**
 * Copyright (C) 2013 Jorge Jimenez (jorge@iryoku.com)
 * Copyright (C) 2013 Jose I. Echevarria (joseignacioechevarria@gmail.com)
 * Copyright (C) 2013 Belen Masia (bmasia@unizar.es)
 * Copyright (C) 2013 Fernando Navarro (fernandn@microsoft.com)
 * Copyright (C) 2013 Diego Gutierrez (diegog@unizar.es)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * this software and associated documentation files (the "Software"), to deal in
 * the Software without restriction, including without limitation the rights to
 * use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
 * of the Software, and to permit persons to whom the Software is furnished to
 * do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software. As clarification, there
 * is no requirement that the copyright notice and permission be included in
 * binary distributions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#ifndef SMAASEPARATEMULTISAMPLE_FRAG_H_
#define SMAASEPARATEMULTISAMPLE_FRAG_H_

#include <string>

struct SMAASeparateMultiSample_frag {
  static const std::string source;
};

const std::string SMAASeparateMultiSample_frag::source = R"glsl(
#version 450 core

layout(location = 0) out vec4 colorSample0;
layout(location = 1) out vec4 colorSample1;
layout(location = 2) out vec4 colorSample2;
layout(location = 3) out vec4 colorSample3;

uniform sampler2DMS colorTex;

void main(void)
{
  ivec2 coord = ivec2(gl_FragCoord.xy);
  colorSample0 = texelFetch(colorTex, coord, 0);
  colorSample1 = texelFetch(colorTex, coord, 1);
  colorSample2 = texelFetch(colorTex, coord, 2);
  colorSample3 = texelFetch(colorTex, coord, 3);
}
)glsl";

#endif  // SMAASEPARATEMULTISAMPLE_FRAG_H_
