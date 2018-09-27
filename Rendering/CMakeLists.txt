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
    Renderer/GL/MapDGL.cpp 
    Renderer/GL/GLResourceManager.cpp 
    Renderer/GL/GLUtility.cpp
    Renderer/GL/OpenGLDriver.cpp
    Renderer/GL/OpenGLContext.cpp 
    Renderer/GL/TypeGL.cpp 
    Renderer/GL/Types.cpp 
    Renderer/GL/GLProfiler.cpp)

  list(APPEND GFXDRIVER_SOURCES 
    Renderer/GL/State/GLBindState.cpp)

  list(APPEND GFXDRIVER_SOURCES 
    Renderer/GL/Resources/Enums.cpp 
    Renderer/GL/Resources/GLResource.cpp 
    Renderer/GL/Resources/GLBaseBuffer.cpp 
    Renderer/GL/Resources/GLBufferLayout.cpp 
    Renderer/GL/Resources/GLFramebuffer.cpp 
    Renderer/GL/Resources/GLIndexBuffer.cpp 
    Renderer/GL/Resources/GLIndirectDrawBuffer.cpp 
    Renderer/GL/Resources/GLPixelBuffer2d.cpp 
    Renderer/GL/Resources/GLShader.cpp 
    Renderer/GL/Resources/GLShaderBlockLayout.cpp 
    Renderer/GL/Resources/GLTexture2d.cpp 
    Renderer/GL/Resources/GLTexture2dArray.cpp 
    Renderer/GL/Resources/GLBlockBuffer.cpp 
    Renderer/GL/Resources/GLVertexArray.cpp 
    Renderer/GL/Resources/GLVertexBuffer.cpp 
    Renderer/GL/Resources/GLLayoutBuffer.cpp)

  find_package(OpenGL REQUIRED COMPONENTS OpenGL EGL)
  list(APPEND GFXDRIVER_LIBS "OpenGL::EGL")

  list(APPEND GFXDRIVER_SOURCES 
    Renderer/GL/egl/EglError.cpp 
    Renderer/GL/egl/EglPlatform.cpp 
    Renderer/GL/egl/EglDisplayManager.cpp 
    Renderer/GL/egl/EglWindow.cpp 
    Renderer/GL/egl/EglContext.cpp) 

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
