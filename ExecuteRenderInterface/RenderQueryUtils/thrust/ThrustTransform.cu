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

#ifndef HAVE_CUDA
#include <cmath>
#endif  // HAVE_CUDA

#include "ExecuteRenderInterface/RenderQueryUtils/thrust/ThrustTransform.h"

namespace QueryRenderer {

#ifndef HAVE_CUDA
using std::log;
using std::tan;
#endif  // HAVE_CUDA

//
// TRANSFORMS
//

__host__ __device__ void LonLatToMercator(double& x, double& y) {
  // standard conversion from EPSG:4326 to EPSG:3857
  x = x * 111319.490778;
  y = 6378136.99911 * log(tan(0.00872664626 * y + 0.785398163397));
}

}  // namespace QueryRenderer
