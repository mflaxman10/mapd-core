set(GFXDRIVER_TYPE "OpenGL" CACHE STRING "GfxDriver type")
set_property(CACHE GFXDRIVER_TYPE PROPERTY STRINGS "OpenGL" "Vulkan")

if(ENABLE_RENDER_LOGGER)
  message(STATUS "Render logging enabled for GfxDriver")
  add_compile_definitions("ENABLE_RENDER_LOGGER")
endif()

set(GFXDRIVER_SOURCES
  DeviceContext.cpp
  DriverInstance.cpp
  Enums.cpp
  GfxContext.cpp
  RenderLogger.cpp
  TypeGLSL.cpp)

list(APPEND GFXDRIVER_SOURCES
  Resources/AttachmentManager.cpp
  Resources/Buffer.cpp
  Resources/BufferLayout.cpp
  Resources/BufferWrapper.cpp
  Resources/Enums.cpp
  Resources/Framebuffer.cpp
  Resources/IndexBuffer.cpp
  Resources/IndirectDrawBuffer.cpp
  Resources/HostVisibleBufferWrapper.cpp
  Resources/LayoutBuffer.cpp
  Resources/PixelBuffer2d.cpp
  Resources/RenderPass.cpp
  Resources/Resource.cpp
  Resources/ResourceManager.cpp
  Resources/ShaderBlockLayout.cpp
  Resources/Texture.cpp
  Resources/Types.cpp
  Resources/VertexBuffer.cpp)

list(APPEND GFXDRIVER_SOURCES
  Pipeline/Material.cpp
  Pipeline/PipelineDescriptor.cpp
  Pipeline/PrimitiveAssembly.cpp
  Pipeline/BufferLayoutManager.cpp)

list(APPEND GFXDRIVER_SOURCES
  Commands/MemoryArena.cpp
  Commands/CommandList.cpp
  Commands/CommandImpls.cpp)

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
  Objects/TileBuilder.cpp)

list(APPEND GFXDRIVER_SOURCES
  ShaderCompiler/JSONSchemas.cpp
  ShaderCompiler/Library.cpp
  ShaderCompiler/ShaderManager.cpp
  ShaderCompiler/ShaderRedecorator.cpp
  ShaderCompiler/ShaderReflection.cpp
  ShaderCompiler/ShaderCache.cpp
  ShaderCompiler/Types.cpp)

list(APPEND GFXDRIVER_SOURCES
  RenderDoc/RenderDoc.cpp)

list(APPEND GFXDRIVER_SOURCES
  Utils/ImageUtils.cpp)

set(GFXDRIVER_DEFS "" PARENT_SCOPE)
set(GFXDRIVER_INCLUDE_DIRS "")
set(GFXDRIVER_LIBS "")

find_package(Glslang REQUIRED)
# Extension enabling. Must match flags specified when building glslang
add_definitions(-DNV_EXTENSIONS -DAMD_EXTENSIONS)
list(APPEND GFXDRIVER_SOURCES
  ShaderCompiler/GlslangWrapper.cpp
  ShaderCompiler/TShaderIRUtils.cpp
  ShaderCompiler/ResourceLimits.cpp)
list(APPEND GFXDRIVER_LIBS ${Glslang_LIBRARIES})

find_package(SpirvCross REQUIRED)
list(APPEND GFXDRIVER_SOURCES
  ShaderCompiler/SpirvCrossUtils.cpp
  ShaderCompiler/SpirvArtifacts.cpp)

list(APPEND GFXDRIVER_LIBS ${SpirvCross_LIBRARIES})

if(ENABLE_VULKAN)
  add_compile_definitions(VK_INSTANCE_APP_VERS_MAJOR=${MAPD_VERSION_MAJOR})
  add_compile_definitions(VK_INSTANCE_APP_VERS_MINOR=${MAPD_VERSION_MINOR})
  add_compile_definitions(VK_INSTANCE_APP_VERS_PATCH=${MAPD_VERSION_PATCH})
  list(APPEND GFXDRIVER_SOURCES
    Drivers/Vulkan/VulkanDriver.cpp
    Drivers/Vulkan/VulkanDebugUtils.cpp
    Drivers/Vulkan/VulkanPlatform.cpp
    Drivers/Vulkan/VulkanPlatformUtils.cpp
    Drivers/Vulkan/VulkanResult.cpp
    Drivers/Vulkan/VulkanPhysicalDevice.cpp
    Drivers/Vulkan/VulkanQueue.cpp
    Drivers/Vulkan/VulkanMemoryMgr.cpp
    Drivers/Vulkan/VulkanDeviceContext.cpp)

  list(APPEND GFXDRIVER_SOURCES
    Drivers/Vulkan/Resources/ImageLayoutManager.cpp
    Drivers/Vulkan/Resources/Utils.cpp
    Drivers/Vulkan/Resources/VulkanBaseBuffer.cpp
    Drivers/Vulkan/Resources/VulkanHostVisibleBufferWrapper.cpp
    Drivers/Vulkan/Resources/VulkanPixelBuffer2d.cpp
    Drivers/Vulkan/Resources/VulkanRenderPass.cpp
    Drivers/Vulkan/Resources/VulkanResourceManager.cpp
    Drivers/Vulkan/Resources/VulkanShaderModule.cpp
    Drivers/Vulkan/Resources/VulkanTexture.cpp
    Drivers/Vulkan/Resources/VulkanFramebuffer.cpp)

  list(APPEND GFXDRIVER_SOURCES
    Drivers/Vulkan/Pipeline/VulkanComputePipeline.cpp
    Drivers/Vulkan/Pipeline/VulkanMaterial.cpp
    Drivers/Vulkan/Pipeline/VulkanPipeline.cpp
    Drivers/Vulkan/Pipeline/VulkanPrimitiveAssembly.cpp)

  list(APPEND GFXDRIVER_SOURCES
    Drivers/Vulkan/Commands/FenceManager.cpp
    Drivers/Vulkan/Commands/VulkanCommandBuffers.cpp
    Drivers/Vulkan/Commands/VulkanCommandExecutor.cpp
    Drivers/Vulkan/Commands/StagingContext.cpp)

  # Vulkan required packages
  find_package(Vulkan REQUIRED)
  list(APPEND GFXDRIVER_INCLUDE_DIRS ${VULKAN_INCLUDE_DIR})
  list(APPEND GFXDRIVER_LIBS ${VULKAN_LIBRARY})
endif()

if(${GFXDRIVER_TYPE} STREQUAL "OpenGL")
  list(APPEND GFXDRIVER_SOURCES
    Drivers/GL/CheckGLError.cpp
    Drivers/GL/GLResourceManager.cpp
    Drivers/GL/OpenGLDriver.cpp
    Drivers/GL/OpenGLContext.cpp
    Drivers/GL/Types.cpp
    Drivers/GL/GLProfiler.cpp)

  list(APPEND GFXDRIVER_SOURCES
    Drivers/GL/State/GLBindState.cpp)

  list(APPEND GFXDRIVER_SOURCES
    Drivers/GL/Commands/GLCommandExecutor.cpp)

  list(APPEND GFXDRIVER_SOURCES
    Drivers/GL/Pipeline/GLPipeline.cpp
    Drivers/GL/Pipeline/GLComputePipeline.cpp
    Drivers/GL/Pipeline/GLPrimitiveAssembly.cpp
    Drivers/GL/Pipeline/GLMaterial.cpp)

  list(APPEND GFXDRIVER_SOURCES
    Drivers/GL/Resources/Enums.cpp
    Drivers/GL/Resources/Utils.cpp
    Drivers/GL/Resources/GLBaseBuffer.cpp
    Drivers/GL/Resources/GLFramebuffer.cpp
    Drivers/GL/Resources/GLHostVisibleBufferWrapper.cpp
    Drivers/GL/Resources/GLPixelBuffer2d.cpp
    Drivers/GL/Resources/GLRenderPass.cpp
    Drivers/GL/Resources/GLShaderProgram.cpp
    Drivers/GL/Resources/GLTexture2d.cpp
    Drivers/GL/Resources/GLTexture2dArray.cpp
    Drivers/GL/Resources/GLVertexArray.cpp)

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

  list(APPEND GFXDRIVER_DEFS "-DOMNISCI_GL")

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
set(_OMNISCI_GL_EGL ${_OMNISCI_GL_EGL} PARENT_SCOPE)
