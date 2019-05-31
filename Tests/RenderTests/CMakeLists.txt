set(EXECUTABLE_OUTPUT_PATH ${CMAKE_CURRENT_BINARY_DIR})
include_directories(${CMAKE_CURRENT_BINARY_DIR})

add_executable(VegaRenderTest VegaRenderTest.cpp VegaRenderTestCpuSetup.cpp)

if(ENABLE_CUDA)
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
      -arch sm_30
      -std=c++14
      ${NVCC_BUILD_TYPE_ARGS}
      -c ${CMAKE_CURRENT_SOURCE_DIR}/VegaRenderTestCudaSetup.cu
    )

  add_custom_target(VegaCudaSetup DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/VegaRenderTestCudaSetup.o)
  add_dependencies(VegaRenderTest VegaCudaSetup)
  set(VEGA_RENDER_TEST_LIBS ${CMAKE_CURRENT_BINARY_DIR}/VegaRenderTestCudaSetup.o)
endif()

add_executable(ShaderCompilerTest ShaderCompilerTest.cpp)

target_compile_definitions(ShaderCompilerTest PRIVATE SHADER_COMPILER_TEST_SOURCE_PATH=\"${CMAKE_CURRENT_SOURCE_DIR}/\")

target_include_directories(VegaRenderTest PRIVATE ${GFXDRIVER_INCLUDE_DIRS})
target_include_directories(ShaderCompilerTest PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/../../QueryRenderer/gen-cpp)

target_link_libraries(VegaRenderTest ${VEGA_RENDER_TEST_LIBS} QueryEngine QueryRenderer GfxDriver CsvImport QueryRunner DataMgr Chunk ${CMAKE_DL_LIBS} ${CUDA_LIBRARIES} ${LLVM_LINKER_FLAGS} ${CURSES_LIBRARIES})
target_link_libraries(ShaderCompilerTest GfxDriver QueryRenderer ShaderTemplates gtest ${Glog_LIBRARIES} ${Boost_LIBRARIES})

add_test(ShaderCompilerTest ShaderCompilerTest ${TEST_ARGS})

add_custom_target(shader_compiler_tests
    COMMAND mkdir -p ${TEST_BASE_PATH}
    COMMAND ${CMAKE_CTEST_COMMAND} --verbose --tests-regex "\"(ShaderCompilerTest)\""
    DEPENDS ShaderCompilerTest)
