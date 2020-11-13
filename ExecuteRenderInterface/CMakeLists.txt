set(EXECUTE_RENDER_INTERFACE_SOURCES RenderHandlerImpl.cpp)
set(EXECUTE_RENDER_INTERFACE_DEPS)
set(EXECUTE_RENDER_INTERFACE_LIBS)
set(EXECUTE_RENDER_INTERFACE_INCLUDE_DIRS)

list(APPEND EXECUTE_RENDER_INTERFACE_SOURCES RenderHandlerImpl.cpp)
list(APPEND EXECUTE_RENDER_INTERFACE_SOURCES
      RenderQueryUtils/SQLSelectedTablesBuilder.cpp
      RenderQueryUtils/ProjHitTestColSqlBuilder.cpp
      RenderQueryUtils/RenderQueryRunner.cpp
      RenderQueryUtils/RenderQueryRunnerAgg.cpp
      RenderQueryUtils/RenderQueryRunnerLeaf.cpp
      RenderQueryUtils/RenderResultProcessor.cpp)

if(ENABLE_CUDA)
  string(TOUPPER "${CMAKE_BUILD_TYPE}" CMAKE_BUILD_TYPE_UPPERCASE)
  if(CMAKE_BUILD_TYPE_UPPERCASE MATCHES DEBUG)
  list(APPEND NVCC_BUILD_TYPE_ARGS -DTHRUST_DEBUG -g)
  else()
  list(APPEND NVCC_BUILD_TYPE_ARGS -O3)
  endif()

  set(MAPD_DEFINITIONS "-DHAVE_CUDA")

  add_custom_command(
      DEPENDS RenderQueryUtils/thrust/ThrustPolygons.cu
      OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/ThrustPolygons.o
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
          -Xcudafe "--diag_suppress=virtual_function_decl_hidden"
          ${NVCC_BUILD_TYPE_ARGS}
          -c ${CMAKE_CURRENT_SOURCE_DIR}/RenderQueryUtils/thrust/ThrustPolygons.cu
      )
  list(APPEND EXECUTE_RENDER_INTERFACE_SOURCES ${CMAKE_CURRENT_BINARY_DIR}/ThrustPolygons.o)

  add_custom_command(
      DEPENDS RenderQueryUtils/thrust/ThrustLines.cu
      OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/ThrustLines.o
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
          -Xcudafe "--diag_suppress=virtual_function_decl_hidden"
          ${NVCC_BUILD_TYPE_ARGS}
          -c ${CMAKE_CURRENT_SOURCE_DIR}/RenderQueryUtils/thrust/ThrustLines.cu
      )
  list(APPEND EXECUTE_RENDER_INTERFACE_SOURCES ${CMAKE_CURRENT_BINARY_DIR}/ThrustLines.o)

  add_custom_command(
      DEPENDS RenderQueryUtils/thrust/ThrustTransform.cu
      OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/ThrustTransform.o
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
          -Xcudafe "--diag_suppress=virtual_function_decl_hidden"
          ${NVCC_BUILD_TYPE_ARGS}
          -c ${CMAKE_CURRENT_SOURCE_DIR}/RenderQueryUtils/thrust/ThrustTransform.cu
      )
  list(APPEND EXECUTE_RENDER_INTERFACE_SOURCES ${CMAKE_CURRENT_BINARY_DIR}/ThrustTransform.o)

  # indicates to cmake that these files can be generated concurrently with other tasks
  add_custom_target(ERIThrustTargets
      DEPENDS
          ${CMAKE_CURRENT_BINARY_DIR}/ThrustPolygons.o
          ${CMAKE_CURRENT_BINARY_DIR}/ThrustLines.o
          ${CMAKE_CURRENT_BINARY_DIR}/ThrustTransform.o
      )

  list(APPEND EXECUTE_RENDER_INTERFACE_DEPS ERIThrustTargets)
else()
  find_package(TBB REQUIRED)
  find_package(Thrust REQUIRED)

  list(APPEND EXECUTE_RENDER_INTERFACE_SOURCES
    RenderQueryUtils/thrust/ThrustPolygons.cu
    RenderQueryUtils/thrust/ThrustLines.cu
    RenderQueryUtils/thrust/ThrustTransform.cu)

  # need to tell the compiler to recognize the .cu files as cpp files.
  set_source_files_properties(
    RenderQueryUtils/thrust/ThrustPolygons.cu
    RenderQueryUtils/thrust/ThrustLines.cu
    RenderQueryUtils/thrust/ThrustTransform.cu
    PROPERTIES LANGUAGE CXX COMPILE_FLAGS "-x c++"
  )

  list(APPEND EXECUTE_RENDER_INTERFACE_LIBS ${TBB_IMPORTED_TARGETS})
  list(APPEND EXECUTE_RENDER_INTERFACE_INCLUDE_DIRS ${THRUST_INCLUDE_DIR})
endif()

add_library(ExecuteRenderInterface ${EXECUTE_RENDER_INTERFACE_SOURCES})
target_include_directories(ExecuteRenderInterface PRIVATE ${EXECUTE_RENDER_INTERFACE_INCLUDE_DIRS})
target_link_libraries(ExecuteRenderInterface ${EXECUTE_RENDER_INTERFACE_LIBS})

if (EXECUTE_RENDER_INTERFACE_DEPS)
  add_dependencies(ExecuteRenderInterface ${EXECUTE_RENDER_INTERFACE_DEPS})
endif()

# NOTE: needed the below calcite include to get access to TFilterPushDownInfo in "gen-cpp/calciteserver_types.h"
# TFilterPushDownInfo is required for RA parsing
add_dependencies(ExecuteRenderInterface Calcite)

if(NOT ENABLE_CUDA)
  target_compile_definitions(ExecuteRenderInterface PRIVATE THRUST_DEVICE_SYSTEM=THRUST_DEVICE_SYSTEM_TBB)
endif()
