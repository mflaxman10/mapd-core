#include "GfxDriver/Resources/ImageView.h"

#include "GfxDriver/Resources/Texture2d.h"
#include "GfxDriver/Resources/Texture2dArray.h"

namespace gfx {

ImageView::ImageView(const Texture2d& image, ImageAspect image_aspect)
    : Resource(image.getDeviceContext(), ResourceType::kImageView)
    , image_aspect_(image_aspect) {}

ImageView::ImageView(const Texture2dArray& image_array, ImageAspect image_aspect)
    : Resource(image_array.getDeviceContext(), ResourceType::kImageView)
    , image_aspect_(image_aspect) {}

}  // namespace gfx
