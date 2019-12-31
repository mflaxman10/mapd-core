set(EXECUTE_RENDER_INTERFACE_SOURCES MapDRenderHandlerImpl.cpp)
set(EXECUTE_RENDER_INTERFACE_LIBS)

if(ENABLE_RENDERING)
  list(APPEND EXECUTE_RENDER_INTERFACE_SOURCES MapDRenderHandlerImpl.cpp)
  list(APPEND EXECUTE_RENDER_INTERFACE_SOURCES
        RenderQueryUtils/SQLSelectedTablesBuilder.cpp
        RenderQueryUtils/ProjHitTestColSqlBuilder.cpp
        RenderQueryUtils/RenderQueryRunner.cpp
        RenderQueryUtils/RenderQueryRunnerAgg.cpp
        RenderQueryUtils/RenderQueryRunnerLeaf.cpp)
endif()

add_library(ExecuteRenderInterface ${EXECUTE_RENDER_INTERFACE_SOURCES})

# NOTE: needed the below calcite include to get access to TFilterPushDownInfo in "gen-cpp/calciteserver_types.h"
# TFilterPushDownInfo is required for RA parsing
add_dependencies(ExecuteRenderInterface Calcite)

target_link_libraries(ExecuteRenderInterface ${EXECUTE_RENDER_INTERFACE_LIBS})
