find_package(PNG REQUIRED)

set(QUERY_RENDERER_LIBS ${PNG_LIBRARIES} muparserx)
set(QUERY_RENDERER_INCLUDE_DIRS)

string(TOLOWER "${CMAKE_BUILD_TYPE}" CMAKE_BUILD_TYPE_LOWER)
if(ENABLE_RENDER_LOGGER AND "${CMAKE_BUILD_TYPE_LOWER}" STREQUAL "debug")
  message(STATUS "Render logging enabled for QueryRenderer")
  add_compile_definitions("ENABLE_RENDER_LOGGER")
endif()

set(QUERY_RENDERER_SOURCES
  PngData.cpp
  QueryDataLayout.cpp
  QueryRenderManager.cpp
  QueryRenderer.cpp
  QueryRendererContext.cpp
  VegaParser.cpp
  PerGpuData.cpp
  GlobalRenderContext.cpp
  PendingRenderClosure.cpp
  ThriftUtils.cpp
  JSONRefObject.cpp
  RenderCmdQueue.cpp
  RenderSessionMgr.cpp
  ResourceTracking.cpp

  Cache/LineMgr.cpp
  Cache/PolyMgr.cpp
  Cache/ResultCache.cpp
  Cache/RowIdHitTestOffsetData.cpp

  Data/BaseQueryDataTable.cpp
  Data/QueryDataTable.cpp
  Data/QueryPolyDataTable.cpp
  Data/QueryLineDataTable.cpp
  Data/QuerySourceDataTable.cpp
  Data/Utils.cpp
  Data/Types.cpp
  Data/Transforms/Enums.cpp
  Data/Transforms/Utils.cpp
  Data/Transforms/BaseXform.cpp
  Data/Transforms/AggXform.cpp
  Data/Transforms/AggXformOp.cpp
  Data/Transforms/FormulaXform.cpp
  Data/Transforms/FormulaXformOp.cpp
  Data/Transforms/XformOp.cpp
  Data/Transforms/Types.cpp
  Data/Transforms/thrust/QueryDataThrustAggregator.cpp)

set(QUERY_CUDA_LIBS "")
if(ENABLE_CUDA)
  find_package(CUDA REQUIRED)
  set(NVCC_BUILD_TYPE_ARGS)

  string(TOUPPER "${CMAKE_BUILD_TYPE}" CMAKE_BUILD_TYPE_UPPERCASE)
  if(CMAKE_BUILD_TYPE_UPPERCASE MATCHES DEBUG)
    list(APPEND NVCC_BUILD_TYPE_ARGS -DTHRUST_DEBUG -g)
  else()
    list(APPEND NVCC_BUILD_TYPE_ARGS -O3)
  endif()

  # TODO(croot): grab MAPD_DEFINITIONS from root CMakeLists.txt
  set(MAPD_DEFINITIONS "-DHAVE_CUDA")

  if(NOT PREFER_STATIC_LIBS)
    list(APPEND MAPD_DEFINITIONS "-DBOOST_LOG_DYN_LINK")
  endif()

  if (SUPPRESS_NULL_LOGGER_DEPRECATION_WARNINGS)
    list(APPEND MAPD_DEFINITIONS "-DSUPPRESS_NULL_LOGGER_DEPRECATION_WARNINGS")
  endif()

  add_custom_command(
      DEPENDS Data/Transforms/thrust/QueryDataThrustAggregator.cu
      OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/QueryDataThrustAggregator.o
      COMMAND nvcc
      ARGS
        -I ${CMAKE_SOURCE_DIR}
        -I ${glbinding_INCLUDE_DIR}
        -I ${CMAKE_SOURCE_DIR}/ThirdParty/rapidjson
        ${MAPD_HOST_COMPILER_FLAG}
        -Xcompiler -fPIC
        -D_FORCE_INLINES
        ${MAPD_DEFINITIONS}
        ${CUDA_COMPILATION_ARCH}
        -std=c++14
        -Xcudafe "--diag_suppress=code_is_unreachable --diag_suppress=declared_but_not_referenced"
        ${NVCC_BUILD_TYPE_ARGS}
        -c ${CMAKE_CURRENT_SOURCE_DIR}/Data/Transforms/thrust/QueryDataThrustAggregator.cu
      )

  add_custom_command(
    DEPENDS Projections/Mercator/MercatorImpl.cu
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/MercatorImpl.o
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
      -Xcudafe "--diag_suppress=code_is_unreachable --diag_suppress=declared_but_not_referenced"
      ${NVCC_BUILD_TYPE_ARGS}
      -c ${CMAKE_CURRENT_SOURCE_DIR}/Projections/Mercator/MercatorImpl.cu
    )


  # indicates to cmake that these files can be generated concurrently with other tasks
  add_custom_target(QueryDataThrustTargets
    DEPENDS
      ${CMAKE_CURRENT_BINARY_DIR}/QueryDataThrustAggregator.o
      ${CMAKE_CURRENT_BINARY_DIR}/MercatorImpl.o
    )

  list(APPEND QUERY_CUDA_LIBS ${CMAKE_CURRENT_BINARY_DIR}/QueryDataThrustAggregator.o ${CMAKE_CURRENT_BINARY_DIR}/MercatorImpl.o)
endif()

list(APPEND QUERY_RENDERER_SOURCES
  Marks/BaseMark.cpp
  Marks/PointMark.cpp
  Marks/PolyMark.cpp
  Marks/LineMark.cpp
  Marks/SymbolMark.cpp
  Marks/SymbolMark_Proc.cpp
  Marks/RenderProperty.cpp
  Marks/Utils.cpp
  Marks/Enums.cpp
  Marks/MarkProjectionShaderPolicy.cpp)

list(APPEND QUERY_RENDERER_SOURCES
  Rendering/QueryAccumTxPool.cpp
  Rendering/QueryFramebuffer.cpp
  Rendering/QueryIdMapPixelBuffer.cpp
  Rendering/HitTestBuffers.cpp
  Rendering/QueryRenderCompositor.cpp
  Rendering/QueryRenderSMAAPass.cpp
  Rendering/SeparateMultiSamplesPass.cpp
  Rendering/DistributedRenderBufferCompositor.cpp
  Rendering/AccumRenderer.cpp)

if (ENABLE_CUDA)
  list(APPEND QUERY_RENDERER_SOURCES
    Rendering/GL/GLTransferContextCudaUtils.cpp
    Rendering/GL/GLTextureTransferContext.cpp
    Rendering/GL/GLMultiGpuCompositor.cpp)
endif()

list(APPEND QUERY_RENDERER_SOURCES
  Scales/ScaleFactory.cpp
  Scales/BaseScale.cpp
  Scales/BaseScaleDomainRangeData.cpp
  Scales/ScaleDomainRangeData.cpp
  Scales/BaseScaleRef.cpp
  Scales/ScaleAccumState.cpp
  Scales/ScaleAccumRenderState.cpp
  Scales/Types.cpp
  Scales/Utils.cpp)

list(APPEND QUERY_RENDERER_SOURCES
  Projections/Projection.cpp
  Projections/ProjectionShader.cpp
  Projections/Utils.cpp)

list(APPEND QUERY_RENDERER_SOURCES
  Utils/AnyDataType.cpp
  Utils/RapidJSONUtils.cpp
  Utils/JSONRefErrorLogger.cpp
  Utils/StringUtils.cpp
  Utils/TimeUtils.cpp
  Utils/TypeUtils.cpp
  Utils/NumericUtils.cpp
  Utils/CudaUtils.cpp)

list(APPEND QUERY_RENDERER_SOURCES
  Interop/QueryBuffer.cpp
  Interop/InteropBufferMgr.cpp)

list (APPEND QUERY_RENDERER_SOURCES
  Interface/RenderSession.cpp
  Interface/SqlSelectedTableInfo.cpp
  Interface/Distributed/RawRenderData.cpp
  Interface/Distributed/RawRenderPassData.cpp)

find_package(BLOSC)

add_library(QueryRenderer ${QUERY_RENDERER_SOURCES} ${QUERY_CUDA_LIBS})
target_include_directories(QueryRenderer PRIVATE ${QUERY_RENDERER_INCLUDE_DIRS} ${GFXDRIVER_INCLUDE_DIRS})
target_link_libraries(QueryRenderer ${QUERY_RENDERER_LIBS})
target_compile_definitions(QueryRenderer PRIVATE ${GFXDRIVER_DEFS})
if(ENABLE_CUDA)
  add_dependencies(QueryRenderer QueryDataThrustTargets)
endif()

if(HOTLOAD_SHADER_TEMPLATE_FILES)
  message(STATUS "Hotloading of shader template strings enabled")
  add_definitions(-DHOTLOAD_SHADER_TEMPLATE_FILES)
  add_definitions(-DQUERY_RENDERER_SOURCE_PATH=\"${CMAKE_CURRENT_SOURCE_DIR}/\")
else()
  include(GenerateShaderTemplates)
  generateShaderTemplates(
    ${CMAKE_SOURCE_DIR}/scripts
    ${CMAKE_CURRENT_SOURCE_DIR}/ShaderManifest.json
    ${CMAKE_CURRENT_BINARY_DIR}/gen-cpp
    ShaderTemplates)
  target_include_directories(QueryRenderer PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/gen-cpp)
  target_link_libraries(QueryRenderer ShaderTemplates)
endif()
