set(GFXDRIVER_TYPE "OpenGL" CACHE STRING "GfxDriver type")
set_property(CACHE GFXDRIVER_TYPE PROPERTY STRINGS "OpenGL" "Vulkan")

set(GFXDRIVER_SOURCES 
  DriverInstance.cpp 
  DeviceContext.cpp 
  Settings/BaseSettings.cpp 
  Settings/IntSettings.cpp 
  Settings/RendererSettings.cpp 
  Settings/StrSettings.cpp 
  Settings/WindowSettings.cpp)

list(APPEND GFXDRIVER_SOURCES 
  Colors/BaseColor4f.cpp 
  Colors/ColorRGBA.cpp 
  Colors/ColorHSL.cpp 
  Colors/ColorLAB.cpp 
  Colors/ColorHCL.cpp 
  Colors/ColorUnion.cpp 
  Colors/Utils.cpp 
  Colors/Types.cpp)

list(APPEND GFXDRIVER_SOURCES 
  ShaderCompiler/Library.cpp
  ShaderCompiler/Builder.cpp)

set(GFXDRIVER_DEFS "" PARENT_SCOPE)
set(GFXDRIVER_INCLUDE_DIRS "")
set(GFXDRIVER_LIBS "")

if(${GFXDRIVER_TYPE} STREQUAL "OpenGL")
  list(APPEND GFXDRIVER_SOURCES 
    Drivers/GL/MapDGL.cpp 
    Drivers/GL/GLResourceManager.cpp 
    Drivers/GL/GLUtility.cpp
    Drivers/GL/OpenGLDriver.cpp
    Drivers/GL/OpenGLContext.cpp 
    Drivers/GL/TypeGL.cpp 
    Drivers/GL/Types.cpp 
    Drivers/GL/GLProfiler.cpp)

  list(APPEND GFXDRIVER_SOURCES 
    Drivers/GL/State/GLBindState.cpp)

  list(APPEND GFXDRIVER_SOURCES 
    Drivers/GL/Resources/Enums.cpp 
    Drivers/GL/Resources/GLResource.cpp 
    Drivers/GL/Resources/GLBaseBuffer.cpp 
    Drivers/GL/Resources/GLBufferLayout.cpp 
    Drivers/GL/Resources/GLFramebuffer.cpp 
    Drivers/GL/Resources/GLIndexBuffer.cpp 
    Drivers/GL/Resources/GLIndirectDrawBuffer.cpp 
    Drivers/GL/Resources/GLPixelBuffer2d.cpp 
    Drivers/GL/Resources/GLShader.cpp 
    Drivers/GL/Resources/GLShaderBlockLayout.cpp 
    Drivers/GL/Resources/GLTexture2d.cpp 
    Drivers/GL/Resources/GLTexture2dArray.cpp 
    Drivers/GL/Resources/GLBlockBuffer.cpp 
    Drivers/GL/Resources/GLVertexArray.cpp 
    Drivers/GL/Resources/GLVertexBuffer.cpp 
    Drivers/GL/Resources/GLLayoutBuffer.cpp)

  find_package(OpenGL REQUIRED COMPONENTS OpenGL EGL)
  list(APPEND GFXDRIVER_LIBS "OpenGL::EGL")

  list(APPEND GFXDRIVER_SOURCES 
    Drivers/GL/egl/EglError.cpp 
    Drivers/GL/egl/EglPlatform.cpp 
    Drivers/GL/egl/EglDisplayManager.cpp 
    Drivers/GL/egl/EglWindow.cpp 
    Drivers/GL/egl/EglContext.cpp) 

  if (TARGET "OpenGL::OpenGL")
    # use GLVND
    list(APPEND GFXDRIVER_LIBS "OpenGL::OpenGL")
  else()
    # use legacy GL
    list(APPEND GFXDRIVER_LIBS "OpenGL::GL")
  endif()

  list(APPEND GFXDRIVER_DEFS "-DMAPDGL")

  # TODO(croot): currently the glbinding build from the dependencies script is EGL-only
  # Until glbinding version 3 comes out we'll need to continue to pull from the
  # fork at https://github.com/vastcharade/glbinding/archive/v2.1.4_egl.tar.gz
  # If we want glx support, we'd need the dependencies script to build two versions
  # of glbinding, one built against glx, the other against egl
  # Version 3 of glbinding is supposed to make this agnostic and work for either
  # at run-time.
  find_package(GLBinding REQUIRED)
  list(APPEND GFXDRIVER_INCLUDE_DIRS "${glbinding_INCLUDE_DIR}")
  list(APPEND GFXDRIVER_LIBS "${glbinding_LIBRARIES}")
endif()

add_library(GfxDriver ${GFXDRIVER_SOURCES})
target_include_directories(GfxDriver PRIVATE ${GFXDRIVER_INCLUDE_DIRS})
target_link_libraries(GfxDriver ${GFXDRIVER_LIBS})
target_compile_definitions(GfxDriver PRIVATE ${GFXDRIVER_DEFS})

# expose the definitions to the parent
set(GFXDRIVER_INCLUDE_DIRS ${GFXDRIVER_INCLUDE_DIRS} PARENT_SCOPE)
set(GFXDRIVER_DEFS ${GFXDRIVER_DEFS} PARENT_SCOPE)
set(_MAPDGL_EGL ${_MAPDGL_EGL} PARENT_SCOPE)
