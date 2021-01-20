set(GFXINTEROP_SOURCES
  InteropBufferManager.cpp
  InteropMapper/InteropMapper.cpp
  InteropMapper/UnstagedHostDeviceMapper.cpp)

# Pick up the defs from GFXDRIVER. Some are unnecesary, like SHADER_ARTIFACTS_ENABLED,
# but easier to just grab all to make sure the ones we care about are set (such as OMNISCI_GL)
set(GFXINTEROP_DEFS ${GFXDRIVER_DEFS})
set(GFXINTEROP_INCLUDE_DIRS "")
set(GFXINTEROP_LIBS "")

if (ENABLE_CUDA)
  list(APPEND GFXINTEROP_SOURCES
    Utils/CudaErrorCheck.cpp
    InteropMapper/Utils/CudaContextUtils.cpp)

  if(ENABLE_VULKAN)
  list(APPEND GFXINTEROP_SOURCES
    InteropMapper/Drivers/Vulkan/CudaVulkanInteropMapper.cpp)
  endif()

  if(${GFXDRIVER_TYPE} STREQUAL "OpenGL")
    list(APPEND GFXINTEROP_SOURCES
      InteropMapper/Drivers/GL/CudaGLInteropMapper.cpp)
  endif()
endif()

if(ENABLE_VULKAN)
  list(APPEND GFXINTEROP_SOURCES
    InteropMapper/Drivers/Vulkan/StagedHostDeviceMapper.cpp)
endif()

add_library(GfxInterop ${GFXINTEROP_SOURCES})
target_include_directories(GfxInterop PRIVATE ${GFXINTEROP_INCLUDE_DIRS})
target_link_libraries(GfxInterop ${GFXINTEROP_LIBS})
target_compile_definitions(GfxInterop PRIVATE ${GFXINTEROP_DEFS})
