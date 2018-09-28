#ifndef GFXDRIVER_MATH_TYPES_H
#define GFXDRIVER_MATH_TYPES_H

namespace GfxDriver {

namespace Math {

template <typename T, int DIMS = 2>
class AABox;

typedef AABox<float, 2> AABox2f;
typedef AABox<double, 2> AABox2d;

}  // namespace Math

}  // namespace GfxDriver

#endif  // GFXDRIVER_MATH_TYPES_H
