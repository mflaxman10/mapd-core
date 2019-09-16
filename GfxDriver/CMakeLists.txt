set(GFXDRIVER_TYPE "OpenGL" CACHE STRING "GfxDriver type")
set_property(CACHE GFXDRIVER_TYPE PROPERTY STRINGS "OpenGL" "Vulkan")

set(GFXDRIVER_SOURCES
  DriverInstance.cpp
  DeviceContext.cpp
  Enums.cpp
  Types.cpp
  Settings/BaseSettings.cpp
  Settings/IntSettings.cpp
  Settings/RendererSettings.cpp
  Settings/StrSettings.cpp
  Settings/WindowSettings.cpp)

list(APPEND GFXDRIVER_SOURCES
  Resources/AttachmentManager.cpp
  Resources/Framebuffer.cpp
  Resources/Resource.cpp
  Resources/Texture2d.cpp
  Resources/Texture2dArray.cpp
  Resources/Buffer.cpp)

list(APPEND GFXDRIVER_SOURCES
  Pipeline/Material.cpp
  Pipeline/PrimitiveAssembly.cpp)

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
  ShaderCompiler/JSONSchemas.cpp
  ShaderCompiler/Library.cpp
  ShaderCompiler/ShaderManager.cpp
  ShaderCompiler/ShaderRedecorator.cpp
  ShaderCompiler/ShaderReflection.cpp)

set(GFXDRIVER_DEFS "" PARENT_SCOPE)
set(GFXDRIVER_INCLUDE_DIRS "")
set(GFXDRIVER_LIBS "")

find_package(Glslang REQUIRED)
# Extension enabling. Must match flags specified when building glslang
add_definitions(-DNV_EXTENSIONS)
list(APPEND GFXDRIVER_SOURCES
  ShaderCompiler/GlslangWrapper.cpp
  ShaderCompiler/TShaderImpl.cpp
  ShaderCompiler/ResourceLimits.cpp)
list(APPEND GFXDRIVER_LIBS ${Glslang_LIBRARIES})

find_package(SpirvCross REQUIRED)
list(APPEND GFXDRIVER_SOURCES
  ShaderCompiler/SpirvCrossUtils.cpp
  ShaderCompiler/SpirvArtifacts.cpp)

list(APPEND GFXDRIVER_LIBS ${SpirvCross_LIBRARIES})

if(ENABLE_VULKAN)
  list(APPEND GFXDRIVER_SOURCES
    Drivers/Vulkan/VulkanDriver.cpp
    Drivers/Vulkan/Platform.cpp
    Drivers/Vulkan/Instance.cpp
    Drivers/Vulkan/Result.cpp
    Drivers/Vulkan/PhysicalDevice.cpp
    Drivers/Vulkan/Queue.cpp
    Drivers/Vulkan/Device.cpp
    Drivers/Vulkan/DeviceMemoryMgr.cpp
    )

  list(APPEND GFXDRIVER_SOURCES
    Drivers/Vulkan/Pipeline/VulkanPrimitiveAssembly.cpp)

  # Vulkan required packages
  find_package(Vulkan REQUIRED)
  list(APPEND GFXDRIVER_INCLUDE_DIRS ${VULKAN_INCLUDE_DIR})
  list(APPEND GFXDRIVER_LIBS ${VULKAN_LIBRARY})
endif()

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
    Drivers/GL/Pipeline/GLPrimitiveAssembly.cpp
    Drivers/GL/Pipeline/GLMaterial.cpp)

  list(APPEND GFXDRIVER_SOURCES
    Drivers/GL/Resources/Enums.cpp
    Drivers/GL/Resources/Utils.cpp
    Drivers/GL/Resources/GLBaseBuffer.cpp
    Drivers/GL/Resources/GLBufferLayout.cpp
    Drivers/GL/Resources/GLFramebuffer.cpp
    Drivers/GL/Resources/GLIndexBuffer.cpp
    Drivers/GL/Resources/GLIndirectDrawBuffer.cpp
    Drivers/GL/Resources/GLPixelBuffer2d.cpp
    Drivers/GL/Resources/GLShader.cpp
    Drivers/GL/Resources/GLShaderAttrInfo.cpp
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
    Drivers/GL/egl/EglContext.cpp)

  if (TARGET "OpenGL::OpenGL")
    # use GLVND
    list(APPEND GFXDRIVER_LIBS "OpenGL::OpenGL")
  else()
    # use legacy GL
    list(APPEND GFXDRIVER_LIBS "OpenGL::GL")
  endif()

  list(APPEND GFXDRIVER_DEFS "-DMAPDGL")

  find_package(GLBinding REQUIRED)
  list(APPEND GFXDRIVER_INCLUDE_DIRS "${glbinding_INCLUDE_DIR}")
  list(APPEND GFXDRIVER_LIBS glbinding::glbinding glbinding::glbinding-aux)
endif()

# only enable shader compiler artifacts during development (pre-release candidate)
if("${MAPD_VERSION_EXTRA}" STREQUAL "dev")
  list(APPEND GFXDRIVER_DEFS "-DSHADER_ARTIFACTS_ENABLED")
endif()

add_library(GfxDriver ${GFXDRIVER_SOURCES})
target_include_directories(GfxDriver PRIVATE ${GFXDRIVER_INCLUDE_DIRS})
target_link_libraries(GfxDriver ${GFXDRIVER_LIBS})
target_compile_definitions(GfxDriver PRIVATE ${GFXDRIVER_DEFS})

# expose the definitions to the parent
set(GFXDRIVER_INCLUDE_DIRS ${GFXDRIVER_INCLUDE_DIRS} PARENT_SCOPE)
set(GFXDRIVER_DEFS ${GFXDRIVER_DEFS} PARENT_SCOPE)
set(_MAPDGL_EGL ${_MAPDGL_EGL} PARENT_SCOPE)
