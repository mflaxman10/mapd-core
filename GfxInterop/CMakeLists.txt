set(GFXINTEROP_SOURCES
  InteropBufferManager.cpp
  InteropMapper.cpp
  UnstagedHostDeviceMapper.cpp)

# Pick up the defs from GFXDRIVER. Some are unnecesary, like SHADER_ARTIFACTS_ENABLED,
# but easier to just grab all to make sure the ones we care about are set (such as OMNISCI_GL)
set(GFXINTEROP_DEFS ${GFXDRIVER_DEFS})
set(GFXINTEROP_INCLUDE_DIRS "")
set(GFXINTEROP_LIBS "")

if (ENABLE_CUDA)
  list(APPEND GFXINTEROP_SOURCES
    Utils/CudaErrorCheck.cpp
    Utils/CudaContextUtils.cpp)
endif()

if(ENABLE_VULKAN)
  list(APPEND GFXINTEROP_SOURCES
    Vulkan/StagedHostDeviceMapper.cpp
    Vulkan/InteropBufferManagerVulkan.cpp)

  if (ENABLE_CUDA)
    list(APPEND GFXINTEROP_SOURCES
      Vulkan/CudaVulkanInteropMapper.cpp)
  endif()
endif()

if(${GFXDRIVER_TYPE} STREQUAL "OpenGL")
  list(APPEND GFXINTEROP_SOURCES
    GL/InteropBufferManagerGL.cpp)

  if (ENABLE_CUDA)
    list(APPEND GFXINTEROP_SOURCES
      GL/CudaGLInteropMapper.cpp)
  endif()
endif()

add_library(GfxInterop ${GFXINTEROP_SOURCES})
target_include_directories(GfxInterop PRIVATE ${GFXINTEROP_INCLUDE_DIRS})
target_link_libraries(GfxInterop ${GFXINTEROP_LIBS})
target_compile_definitions(GfxInterop PRIVATE ${GFXINTEROP_DEFS})
