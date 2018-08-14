set(RENDERER_TYPE "OpenGL" CACHE STRING "Renderer type")
set_property(CACHE RENDERER_TYPE PROPERTY STRINGS "OpenGL")

set(RENDERING_SOURCES 
  RendererFactory.cpp 
  Window.cpp 
  Renderer.cpp 
  Settings/BaseSettings.cpp 
  Settings/IntSettings.cpp 
  Settings/RendererSettings.cpp 
  Settings/StrSettings.cpp 
  Settings/WindowSettings.cpp)

list(APPEND RENDERING_SOURCES 
  Colors/BaseColor4f.cpp 
  Colors/ColorRGBA.cpp 
  Colors/ColorHSL.cpp 
  Colors/ColorLAB.cpp 
  Colors/ColorHCL.cpp 
  Colors/ColorUnion.cpp 
  Colors/Utils.cpp 
  Colors/Types.cpp)

list(APPEND RENDERING_SOURCES 
  ShaderCompiler/Library.cpp)

set(RENDERING_DEFS "" PARENT_SCOPE)
set(RENDERING_INCLUDE_DIRS "")
set(RENDERING_LIBS "")

if(${RENDERER_TYPE} STREQUAL "OpenGL")
  list(APPEND RENDERING_SOURCES 
    Renderer/GL/MapDGL.cpp 
    Renderer/GL/GLWindow.cpp 
    Renderer/GL/GLResourceManager.cpp 
    Renderer/GL/GLUtility.cpp 
    Renderer/GL/GLRenderer.cpp 
    Renderer/GL/TypeGL.cpp 
    Renderer/GL/Types.cpp 
    Renderer/GL/GLProfiler.cpp)

  list(APPEND RENDERING_SOURCES 
    Renderer/GL/State/GLBindState.cpp)

  list(APPEND RENDERING_SOURCES 
    Renderer/GL/Resources/Enums.cpp 
    Renderer/GL/Resources/GLResource.cpp 
    Renderer/GL/Resources/GLBaseBuffer.cpp 
    Renderer/GL/Resources/GLBufferLayout.cpp 
    Renderer/GL/Resources/GLFramebuffer.cpp 
    Renderer/GL/Resources/GLIndexBuffer.cpp 
    Renderer/GL/Resources/GLIndirectDrawBuffer.cpp 
    Renderer/GL/Resources/GLPixelBuffer2d.cpp 
    Renderer/GL/Resources/GLRenderbuffer.cpp 
    Renderer/GL/Resources/GLShader.cpp 
    Renderer/GL/Resources/GLShaderBlockLayout.cpp 
    Renderer/GL/Resources/GLTexture2d.cpp 
    Renderer/GL/Resources/GLTexture2dArray.cpp 
    Renderer/GL/Resources/GLBlockBuffer.cpp 
    Renderer/GL/Resources/GLVertexArray.cpp 
    Renderer/GL/Resources/GLVertexBuffer.cpp 
    Renderer/GL/Resources/GLLayoutBuffer.cpp)

  if(UNIX)
    set(RENDERER_CONTEXT_TYPE "EGL" CACHE STRING "Renderer context type")
    set_property(CACHE RENDERER_CONTEXT_TYPE PROPERTY STRINGS "GLX" "EGL")

    message(STATUS "Render context type: " ${RENDERER_CONTEXT_TYPE})

    if(${RENDERER_CONTEXT_TYPE} STREQUAL "GLX")
      set(_MAPDGL_X11 1)
    elseif(${RENDERER_CONTEXT_TYPE} STREQUAL "EGL")
      set(_MAPDGL_EGL 1)
    endif()
  endif()

  if(_MAPDGL_X11)
    find_package(OpenGL REQUIRED COMPONENTS OpenGL GLX)
    list(APPEND RENDERING_LIBS "OpenGL::GLX")

    list(APPEND RENDERING_SOURCES 
      Renderer/GL/glx/X11DisplayManager.cpp 
      Renderer/GL/glx/X11RendererFactory.cpp 
      Renderer/GL/glx/GlxGLWindow.cpp 
      Renderer/GL/glx/GlxGLRenderer.cpp 
      Renderer/GL/glx/GlxUtils.cpp)

    list(APPEND RENDERING_DEFS "-DMAPDGL_GLX")
  elseif(_MAPDGL_EGL)
    find_package(OpenGL REQUIRED COMPONENTS OpenGL EGL)
    list(APPEND RENDERING_LIBS "OpenGL::EGL")

    list(APPEND RENDERING_SOURCES 
      Renderer/GL/egl/MapDEGL.cpp 
      Renderer/GL/egl/EglUtils.cpp 
      Renderer/GL/egl/EglRendererFactory.cpp 
      Renderer/GL/egl/EglDisplayManager.cpp 
      Renderer/GL/egl/EglGLWindow.cpp 
      Renderer/GL/egl/EglGLRenderer.cpp) 
    list(APPEND RENDERING_DEFS "-DMAPDGL_EGL")
  endif()

  if (TARGET "OpenGL::OpenGL")
    # use GLVND
    list(APPEND RENDERING_LIBS "OpenGL::OpenGL")
  else()
    # use legacy GL
    list(APPEND RENDERING_LIBS "OpenGL::GL")
  endif()

  list(APPEND RENDERING_DEFS "-DMAPDGL")

  # TODO(croot): currently the glbinding build from the dependencies script is EGL-only
  # Until glbinding version 3 comes out we'll need to continue to pull from the
  # fork at https://github.com/vastcharade/glbinding/archive/v2.1.4_egl.tar.gz
  # If we want glx support, we'd need the dependencies script to build to versions
  # of glbinding, one built against glx, the other against egl
  # Version 3 of glbinding is supposed to make this agnostic and work for either
  # at run-time.
  find_package(GLBinding REQUIRED)
  list(APPEND RENDERING_INCLUDE_DIRS "${glbinding_INCLUDE_DIR}")
  list(APPEND RENDERING_LIBS "${glbinding_LIBRARIES}")

endif()

add_library(Rendering ${RENDERING_SOURCES})
target_include_directories(Rendering PRIVATE ${RENDERING_INCLUDE_DIRS})
target_link_libraries(Rendering ${RENDERING_LIBS})
target_compile_definitions(Rendering PRIVATE ${RENDERING_DEFS})

# expose the definitions to the parent
set(RENDERING_INCLUDE_DIRS ${RENDERING_INCLUDE_DIRS} PARENT_SCOPE)
set(RENDERING_DEFS ${RENDERING_DEFS} PARENT_SCOPE)
set(_MAPDGL_EGL ${_MAPDGL_EGL} PARENT_SCOPE)
set(_MAPDGL_X11 ${_MAPDGL_X11} PARENT_SCOPE)
