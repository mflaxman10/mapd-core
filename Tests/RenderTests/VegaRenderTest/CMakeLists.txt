set(EXECUTABLE_OUTPUT_PATH ${CMAKE_CURRENT_BINARY_DIR})
include_directories(${CMAKE_CURRENT_BINARY_DIR})

add_executable(VegaRenderTest VegaRenderTest.cpp VegaRenderTestCpuSetup.cpp)

set(VEGA_RENDER_TEST_LIBS ${MAPD_LIBRARIES} ${LLVM_LINKER_FLAGS} ${Boost_LIBRARIES})
list(APPEND VEGA_RENDER_TEST_LIBS mapd_thrift)

if(ENABLE_CUDA)
  message(DEBUG "Tests/RenderTests/VegaRenderTest CUDA_COMPILATION_ARCH: ${CUDA_COMPILATION_ARCH}")
  set(MAPD_DEFINITIONS -DHAVE_CUDA)
  if (SUPPRESS_NULL_LOGGER_DEPRECATION_WARNINGS)
    list(APPEND MAPD_DEFINITIONS -DSUPPRESS_NULL_LOGGER_DEPRECATION_WARNINGS)
  endif()

  if(CMAKE_BUILD_TYPE MATCHES DEBUG)
    list(APPEND NVCC_BUILD_TYPE_ARGS -DTHRUST_DEBUG -g)
  else()
    list(APPEND NVCC_BUILD_TYPE_ARGS -O3)
  endif()

  add_custom_command(
    DEPENDS VegaRenderTestCudaSetup.cu
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/VegaRenderTestCudaSetup.o
    COMMAND nvcc
    ARGS
      -I ${CMAKE_SOURCE_DIR}
      -I ${glbinding_INCLUDE_DIR}
      ${MAPD_HOST_COMPILER_FLAG}
      -Xcompiler -fPIC
      -D_FORCE_INLINES
      ${MAPD_DEFINITIONS}
      ${CUDA_COMPILATION_ARCH}
      -std=c++14
      ${NVCC_BUILD_TYPE_ARGS}
      -c ${CMAKE_CURRENT_SOURCE_DIR}/VegaRenderTestCudaSetup.cu
    )

  add_custom_target(VegaCudaSetup DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/VegaRenderTestCudaSetup.o)
  add_dependencies(VegaRenderTest VegaCudaSetup)
  list(APPEND VEGA_RENDER_TEST_LIBS GfxDriver ${MAPD_LIBRARIES} ${CUDA_LIBRARIES} ${CMAKE_CURRENT_BINARY_DIR}/VegaRenderTestCudaSetup.o)
endif()

target_include_directories(VegaRenderTest PRIVATE ${GFXDRIVER_INCLUDE_DIRS})
target_link_libraries(VegaRenderTest ${VEGA_RENDER_TEST_LIBS})
