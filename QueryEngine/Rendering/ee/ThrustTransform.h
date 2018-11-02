/*
 * Copyright 2018 MapD Technologies, Inc.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#ifndef _QUERYENGINE_RENDERING_EE_THRUSTTRANSFORM_H_
#define _QUERYENGINE_RENDERING_EE_THRUSTTRANSFORM_H_

namespace QueryEngine {
namespace Rendering {
namespace thrust {

enum class TransformMode { kPassThrough, kLonLatToMercator };

using TransformFunctionPtr = void (*)(double&, double&);

__host__ __device__ void LonLatToMercator(double& x, double& y);

}  // namespace thrust
}  // namespace Rendering
}  // namespace QueryEngine

#endif  // _QUERYENGINE_RENDERING_EE_THRUSTLINES_H_
