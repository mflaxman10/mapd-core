set(EXECUTABLE_OUTPUT_PATH ${CMAKE_CURRENT_BINARY_DIR})
include_directories(${CMAKE_CURRENT_BINARY_DIR})

add_subdirectory(VegaRenderTest)

add_executable(ShaderCompilerTest ShaderCompiler/ShaderCompilerTest.cpp)

target_compile_definitions(ShaderCompilerTest PRIVATE SHADER_COMPILER_TEST_SOURCE_PATH=\"${CMAKE_CURRENT_SOURCE_DIR}/\")

target_include_directories(ShaderCompilerTest PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/../../QueryRenderer/gen-cpp)

target_link_libraries(ShaderCompilerTest gtest GfxDriver Shared ShaderTemplates)

set(TEST_ARGS "--gtest_output=xml:../../")
add_test(ShaderCompilerTest ShaderCompilerTest ${TEST_ARGS})

set(RENDER_SANITY_TESTS
  ShaderCompilerTest
)

set_tests_properties(${RENDER_SANITY_TESTS} PROPERTIES LABELS "render_sanity")

add_custom_target(render_sanity_tests
    COMMAND env ${CMAKE_CTEST_COMMAND} --verbose --label-regex render_sanity
    DEPENDS ${RENDER_SANITY_TESTS})

add_custom_target(shader_compiler_tests
    COMMAND ${CMAKE_CTEST_COMMAND} --verbose --tests-regex "\"(ShaderCompilerTest)\""
    DEPENDS ShaderCompilerTest)
