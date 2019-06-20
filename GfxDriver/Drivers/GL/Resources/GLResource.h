#ifndef GFXDRIVER_GL_RESOURCES_GLRESOURCE_H_
#define GFXDRIVER_GL_RESOURCES_GLRESOURCE_H_

//
// This header currently only exists to centralize/minimize header changes in the other
// classes while I work out exactly what the hell needs to #include what
// Simon 5/15/19
//

#include <GfxDriver/Resources/Resource.h>

#include "../../../RenderError.h"
#include "../Types.h"

#include "Enums.h"
#include "Types.h"

#include <glbinding/gl/types.h>
#include "../State/GLBindState.h"

#include <thread>
#include "Shared/Logger.h"

namespace GfxDriver {

class ResourceManager;

}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_GLRESOURCE_H_
