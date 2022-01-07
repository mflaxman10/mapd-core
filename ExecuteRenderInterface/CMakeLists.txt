set(EXECUTE_RENDER_INTERFACE_SOURCES)
set(EXECUTE_RENDER_INTERFACE_DEPS)
set(EXECUTE_RENDER_INTERFACE_LIBS)
set(EXECUTE_RENDER_INTERFACE_INCLUDE_DIRS)

list(APPEND EXECUTE_RENDER_INTERFACE_SOURCES
      RenderHandlerImpl.cpp
      RenderQueryUtils/SQLSelectedTablesBuilder.cpp
      RenderQueryUtils/ProjHitTestColSqlBuilder.cpp
      RenderQueryUtils/RenderQueryRunner.cpp
      RenderQueryUtils/RenderQueryRunnerAgg.cpp
      RenderQueryUtils/RenderQueryRunnerLeaf.cpp
      RenderQueryUtils/RenderResultProcessor.cpp
      RenderQueryUtils/thrust/ThrustPolygons.cu
      RenderQueryUtils/thrust/ThrustLines.cu)

add_library(ExecuteRenderInterface ${EXECUTE_RENDER_INTERFACE_SOURCES})

if(ENABLE_CUDA)
  target_compile_options(ExecuteRenderInterface PUBLIC $<$<COMPILE_LANGUAGE:CUDA>:
    -Xcudafe --diag_suppress=virtual_function_decl_hidden>)
else()
  find_package(TBB REQUIRED)
  find_package(Thrust REQUIRED)

  # need to tell the compiler to recognize the .cu files as cpp files.
  set_source_files_properties(
    RenderQueryUtils/thrust/ThrustPolygons.cu
    RenderQueryUtils/thrust/ThrustLines.cu
    PROPERTIES LANGUAGE CXX COMPILE_FLAGS "-x c++"
  )

  list(APPEND EXECUTE_RENDER_INTERFACE_LIBS ${TBB_IMPORTED_TARGETS})
  list(APPEND EXECUTE_RENDER_INTERFACE_INCLUDE_DIRS ${THRUST_INCLUDE_DIR})
endif()

if(EXECUTE_RENDER_INTERFACE_DEPS)
  add_dependencies(ExecuteRenderInterface ${EXECUTE_RENDER_INTERFACE_DEPS})
endif()

target_include_directories(ExecuteRenderInterface PRIVATE ${EXECUTE_RENDER_INTERFACE_INCLUDE_DIRS})
target_link_libraries(ExecuteRenderInterface ${EXECUTE_RENDER_INTERFACE_LIBS})

# NOTE: needed the below calcite include to get access to TFilterPushDownInfo in "gen-cpp/calciteserver_types.h"
# TFilterPushDownInfo is required for RA parsing
add_dependencies(ExecuteRenderInterface Calcite)

if(NOT ENABLE_CUDA)
  target_compile_definitions(ExecuteRenderInterface PRIVATE THRUST_DEVICE_SYSTEM=THRUST_DEVICE_SYSTEM_TBB)
endif()
