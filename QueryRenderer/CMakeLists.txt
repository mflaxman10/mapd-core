find_package(PNG REQUIRED)

set(QUERY_RENDERER_LIBS ${PNG_LIBRARIES} muparserx)
set(QUERY_RENDERER_INCLUDE_DIRS ${CMAKE_SOURCE_DIR}/ThirdParty/rapidjson)

if(ENABLE_RENDER_LOGGER)
  message(STATUS "Render logging enabled for QueryRenderer")
  add_compile_definitions("ENABLE_RENDER_LOGGER")
endif()

set(QUERY_RENDERER_SOURCES
  PngData.cpp
  QueryDataLayout.cpp
  QueryRenderManager.cpp
  Renderer.cpp
  QueryRendererContext.cpp
  VegaParser.cpp
  PerGpuData.cpp
  GlobalRenderContext.cpp
  PendingRenderClosure.cpp
  ThriftUtils.cpp
  JSONRefObject.cpp
  RenderCmdQueue.cpp
  RenderSession.cpp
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
  Data/Transforms/XformOp.cpp
  Data/Transforms/OpEvaluator.cpp
  Data/Transforms/Aggregate/AggXform.cpp
  Data/Transforms/Aggregate/AggXformOp.cpp
  Data/Transforms/Aggregate/ValidateUtils.cpp
  Data/Transforms/Aggregate/EvaluateUtils.cpp
  Data/Transforms/Aggregate/thrust/ThrustOpEvaluator.cpp
  Data/Transforms/Formula/FormulaXform.cpp
  Data/Transforms/Formula/FormulaXformOp.cpp)

list(APPEND QUERY_RENDERER_SOURCES
  Data/Transforms/Aggregate/Ops/AvgOp.cpp
  Data/Transforms/Aggregate/Ops/CountOp.cpp
  Data/Transforms/Aggregate/Ops/CountDistinctOp.cpp
  Data/Transforms/Aggregate/Ops/DistinctOp.cpp
  Data/Transforms/Aggregate/Ops/DistinctHistogramOp.cpp
  Data/Transforms/Aggregate/Ops/DistinctHistogramProps.cpp
  Data/Transforms/Aggregate/Ops/MinMaxOp.cpp
  Data/Transforms/Aggregate/Ops/MissingOp.cpp
  Data/Transforms/Aggregate/Ops/QuantileOp.cpp
  Data/Transforms/Aggregate/Ops/QuantileProps.cpp
  Data/Transforms/Aggregate/Ops/SumOp.cpp
  Data/Transforms/Aggregate/Ops/SqDiffSumOp.cpp
  Data/Transforms/Aggregate/Ops/StdDevOp.cpp
  Data/Transforms/Aggregate/Ops/TopBottomKOp.cpp
  Data/Transforms/Aggregate/Ops/ValidOp.cpp
  Data/Transforms/Aggregate/Ops/VarianceOp.cpp

  Data/Transforms/Aggregate/thrust/CountOpEvaluator.cpp
  Data/Transforms/Aggregate/thrust/DistinctHistogramOpEvaluator.cpp
  Data/Transforms/Aggregate/thrust/DistinctOpEvaluator.cpp
  Data/Transforms/Aggregate/thrust/MinMaxOpEvaluator.cpp
  Data/Transforms/Aggregate/thrust/MissingOpEvaluator.cpp
  Data/Transforms/Aggregate/thrust/QuantileOpEvaluator.cpp
  Data/Transforms/Aggregate/thrust/SumOpEvaluator.cpp
  Data/Transforms/Aggregate/thrust/SqDiffSumOpEvaluator.cpp
  Data/Transforms/Aggregate/thrust/ValidOpEvaluator.cpp
)

set (AGG_OPS
    Data/Transforms/Aggregate/thrust/Ops/CountOp.cu
    Data/Transforms/Aggregate/thrust/Ops/ValidOp.cu
    Data/Transforms/Aggregate/thrust/Ops/MissingOp.cu
    Data/Transforms/Aggregate/thrust/Ops/MinOp.cu
    Data/Transforms/Aggregate/thrust/Ops/MaxOp.cu
    Data/Transforms/Aggregate/thrust/Ops/SumOp.cu
    Data/Transforms/Aggregate/thrust/Ops/SqDiffSumOp.cu
    Data/Transforms/Aggregate/thrust/Ops/DistinctOp.cu
    Data/Transforms/Aggregate/thrust/Ops/DistinctHistogramOp.cu
    Data/Transforms/Aggregate/thrust/Ops/QuantileOp.cu
    Data/Transforms/Aggregate/thrust/Ops/TopBottomKOp.cu)

list(APPEND QUERY_RENDERER_SOURCES ${AGG_OPS})

if(ENABLE_CUDA)
  list(APPEND QUERY_RENDERER_SOURCES Data/Transforms/Aggregate/thrust/ThrustOpExecutorImplFactoryCuda.cu)
else()
  find_package(TBB REQUIRED)
  find_package(Thrust REQUIRED)

  list(APPEND QUERY_RENDERER_SOURCES Data/Transforms/Aggregate/thrust/ThrustOpExecutorImplFactoryTbb.cpp)

  # need to tell the compiler to recognize the .cu files as cpp files.
  set_source_files_properties(
    ${AGG_OPS}
    PROPERTIES LANGUAGE CXX COMPILE_FLAGS "-x c++"
  )

  list(APPEND QUERY_RENDERER_LIBS ${TBB_IMPORTED_TARGETS})
  list(APPEND QUERY_RENDERER_INCLUDE_DIRS ${THRUST_INCLUDE_DIR})
endif()

list(APPEND QUERY_RENDERER_SOURCES
  Marks/BaseMark.cpp
  Marks/PointMark.cpp
  Marks/PolyMark.cpp
  Marks/LineMark.cpp
  Marks/SymbolMark.cpp
  Marks/SymbolMark_Proc.cpp
  Marks/SymbolDefinitions.cpp
  Marks/WindBarbDefinitions.cpp
  Marks/WindBarbMark.cpp
  Marks/BaseRenderProperty.cpp
  Marks/RenderProperty.cpp
  Marks/RenderPropertyContainer.cpp
  Marks/Utils.cpp
  Marks/Enums.cpp
  Marks/MarkProjectionShaderPolicy.cpp)

list(APPEND QUERY_RENDERER_SOURCES
  Rendering/QueryFramebuffer.cpp
  Rendering/QueryIdMapPixelBuffer.cpp
  Rendering/HitTestBuffers.cpp
  Rendering/QueryRenderSMAAPass.cpp
  Rendering/SeparateMultiSamplesPass.cpp
  Rendering/TextureTransferContext.cpp
  Rendering/MultiGpuCompositor.cpp
  Rendering/DistributedCompositor.cpp
  Rendering/AccumRenderer.cpp)

if (ENABLE_CUDA)
  list(APPEND QUERY_RENDERER_SOURCES
    Rendering/Vulkan/VulkanTextureTransferContext.cpp
    Rendering/Vulkan/VulkanTextureTransferContextCudaUtils.cpp)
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
  Utils/NumericUtils.cpp)

list(APPEND QUERY_RENDERER_SOURCES
  Interop/QueryBuffer.cpp
  Interop/InteropBufferMgr.cpp)

list (APPEND QUERY_RENDERER_SOURCES
  Interface/RenderSessionKey.cpp
  Interface/SqlSelectedTableInfo.cpp
  Interface/Distributed/RawRenderData.cpp
  Interface/Distributed/RawRenderPassData.cpp)

if(ENABLE_CUDA)
  # /opt/cuda/include/cub/detail/device_synchronize.cuh:33: warning: ignoring ‘#pragma nv_exec_check_disable ’
  set_source_files_properties(Data/Transforms/OpEvaluator.cpp
                              Data/Transforms/Aggregate/thrust/ThrustOpEvaluator.cpp
                              Data/Transforms/Aggregate/EvaluateUtils.cpp
                              Data/Transforms/Aggregate/Ops/CountOp.cpp
                              Data/Transforms/Aggregate/Ops/DistinctOp.cpp
                              Data/Transforms/Aggregate/Ops/MinMaxOp.cpp
                              Data/Transforms/Aggregate/Ops/DistinctHistogramOp.cpp
                              Data/Transforms/Aggregate/Ops/MissingOp.cpp
                              Data/Transforms/Aggregate/Ops/QuantileOp.cpp
                              Data/Transforms/Aggregate/Ops/SumOp.cpp
                              Data/Transforms/Aggregate/Ops/SqDiffSumOp.cpp
                              Data/Transforms/Aggregate/thrust/MinMaxOpEvaluator.cpp
                              Data/Transforms/Aggregate/Ops/ValidOp.cpp
                              Data/Transforms/Aggregate/Ops/TopBottomKOp.cpp
                              Data/Transforms/Aggregate/thrust/CountOpEvaluator.cpp
                              Data/Transforms/Aggregate/thrust/MissingOpEvaluator.cpp
                              Data/Transforms/Aggregate/thrust/DistinctOpEvaluator.cpp
                              Data/Transforms/Aggregate/thrust/SumOpEvaluator.cpp
                              Data/Transforms/Aggregate/thrust/DistinctHistogramOpEvaluator.cpp
                              Data/Transforms/Aggregate/thrust/SqDiffSumOpEvaluator.cpp
                              Data/Transforms/Aggregate/thrust/ValidOpEvaluator.cpp
                              Data/Transforms/Aggregate/thrust/QuantileOpEvaluator.cpp
                              PROPERTIES COMPILE_OPTIONS "-Wno-unknown-pragmas")
endif()

find_package(BLOSC)

find_package(GLM REQUIRED)

add_library(QueryRenderer ${QUERY_RENDERER_SOURCES})
target_include_directories(QueryRenderer PRIVATE ${QUERY_RENDERER_INCLUDE_DIRS} ${GFXDRIVER_INCLUDE_DIRS})
target_link_libraries(QueryRenderer ${QUERY_RENDERER_LIBS})
target_compile_definitions(QueryRenderer PRIVATE ${GFXDRIVER_DEFS})

if(NOT ENABLE_CUDA)
  # NOTE: because of a very ugly long header chain, many .cpp files in QueryRenderer unnecessarily include thrust headers,
  # so we need to set the THRUST_DEVICE_SYSTEM pretty much for the entire library, even tho it should only really need to be set
  # for the .cu files. Without setting the THRUST_DEVICE_SYSTEM for the library here, the thrust headers are compiled using the
  # default CUDA backend, which conflicts and throws an error. An example compilation error looks like the following:
  #
  # In file included from /usr/local/mapd-deps/lib/../include/thrust/type_traits/is_trivially_relocatable.h:192:0,
  #  from /usr/local/mapd-deps/lib/../include/thrust/system/detail/sequential/copy.inl:24,
  #  from /usr/local/mapd-deps/lib/../include/thrust/system/detail/sequential/copy.h:62,
  #  from /usr/local/mapd-deps/lib/../include/thrust/system/cpp/detail/copy.h:22,
  #  from /usr/local/mapd-deps/lib/../include/thrust/system/cpp/execution_policy.h:36,
  #  from /usr/local/mapd-deps/lib/../include/thrust/execution_policy.h:30,
  #  from /home/chris/src/MapD/mapd-core-internal/DataMgr/Allocators/thrust/DataMgrAllocationPolicy.h:19,
  #  from /home/chris/src/MapD/mapd-core-internal/QueryRenderer/Utils/thrust/ThrustExecutionContext.h:5,
  #  from /home/chris/src/MapD/mapd-core-internal/QueryRenderer/Marks/../Scales/../Data/Transforms/Aggregate/thrust/ThrustOpEvaluator.h:10,
  #  from /home/chris/src/MapD/mapd-core-internal/QueryRenderer/Marks/../Scales/../Data/Transforms/Aggregate/AggXformOp.h:5,
  #  from /home/chris/src/MapD/mapd-core-internal/QueryRenderer/Marks/../Scales/../Data/Transforms/Aggregate/AggXform.h:10,
  #  from /home/chris/src/MapD/mapd-core-internal/QueryRenderer/Marks/../Scales/../Data/QuerySourceDataTable.h:5,
  #  from /home/chris/src/MapD/mapd-core-internal/QueryRenderer/Marks/../Scales/ScaleDomainRangeData.h:10,
  #  from /home/chris/src/MapD/mapd-core-internal/QueryRenderer/Marks/../Scales/ScaleRef.h:7,
  #  from /home/chris/src/MapD/mapd-core-internal/QueryRenderer/Marks/RenderProperty.h:9,
  #  from /home/chris/src/MapD/mapd-core-internal/QueryRenderer/Marks/BaseMark.h:7,
  #  from /home/chris/src/MapD/mapd-core-internal/QueryRenderer/QueryRendererContext.cpp:19:
  #    /usr/local/mapd-deps/lib/../include/thrust/system/cuda/detail/guarded_cuda_runtime_api.h:38:10: fatal error: cuda_runtime_api.h: No such file or directory
  # .  #include <cuda_runtime_api.h>
  #
  # TODO(croot); fix this awful header chain
  target_compile_definitions(QueryRenderer PRIVATE THRUST_DEVICE_SYSTEM=THRUST_DEVICE_SYSTEM_TBB)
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
