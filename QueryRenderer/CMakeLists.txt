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
  Renderer.cpp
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
  Data/Transforms/XformOp.cpp
  Data/Transforms/OpEvaluator.cpp
  Data/Transforms/Aggregate/AggXform.cpp
  Data/Transforms/Aggregate/AggXformOp.cpp
  Data/Transforms/Aggregate/thrust/QueryDataThrustAggregator.cpp
  Data/Transforms/Formula/FormulaXform.cpp
  Data/Transforms/Formula/FormulaXformOp.cpp)

set(RENDER_COMPUTE_LIBS "")

set (AGG_OPS
  Data/Transforms/Aggregate/thrust/Ops/AggCountOp.cu
  Data/Transforms/Aggregate/thrust/Ops/AggValidOp.cu
  Data/Transforms/Aggregate/thrust/Ops/AggMissingOp.cu
  Data/Transforms/Aggregate/thrust/Ops/AggMinOp.cu
  Data/Transforms/Aggregate/thrust/Ops/AggMaxOp.cu
  Data/Transforms/Aggregate/thrust/Ops/AggSumOp.cu
  Data/Transforms/Aggregate/thrust/Ops/AggSqDiffSumOp.cu
  Data/Transforms/Aggregate/thrust/Ops/AggDistinctOp.cu
  Data/Transforms/Aggregate/thrust/Ops/AggDistinctHistogramOp.cu
  Data/Transforms/Aggregate/thrust/Ops/AggQuantileOp.cu
  Data/Transforms/Aggregate/thrust/Ops/AggTopBottomKOp.cu)

if(ENABLE_CUDA)
  message(DEBUG "QueryRenderer CUDA_COMPILATION_ARCH: ${CUDA_COMPILATION_ARCH}")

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

  function (add_nvcc_targets filenames)
    foreach (filename IN ITEMS ${filenames})
      get_filename_component(output_name ${filename} NAME_WE)
      string(APPEND output_name ".o")

      # TODO: use cmake_path when we bump up to cmake v3.20:
      # https://cmake.org/cmake/help/latest/command/cmake_path.html#command:cmake_path
      string(PREPEND output_name "${CMAKE_CURRENT_BINARY_DIR}/")

      add_custom_command(
        DEPENDS ${filename}
        OUTPUT ${output_name}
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
          -c ${CMAKE_CURRENT_SOURCE_DIR}/${filename}
        )

      list(APPEND NVCC_TARGETS ${output_name})
    endforeach()
    set(NVCC_TARGETS ${NVCC_TARGETS} PARENT_SCOPE)
  endfunction()

  # NVCC_TARGETS will be filled in by the later add_nvcc_targets call
  set (NVCC_TARGETS)
  add_nvcc_targets("${AGG_OPS}")

  # indicates to cmake that these files can be generated concurrently with other tasks
  add_custom_target(QueryDataThrustTargets DEPENDS ${NVCC_TARGETS})

  list(APPEND RENDER_COMPUTE_LIBS ${NVCC_TARGETS})
else()
  find_package(TBB REQUIRED)
  find_package(Thrust REQUIRED)

  list(APPEND QUERY_RENDERER_SOURCES ${AGG_OPS})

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
  Marks/RenderProperty.cpp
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
    Rendering/GL/GLTransferContextCudaUtils.cpp
    Rendering/GL/GLTextureTransferContext.cpp)

  if (ENABLE_VULKAN)
    list(APPEND QUERY_RENDERER_SOURCES
      Rendering/Vulkan/VulkanTextureTransferContext.cpp
      Rendering/Vulkan/VulkanTextureTransferContextCudaUtils.cpp)
  endif()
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
  Interface/RenderSession.cpp
  Interface/SqlSelectedTableInfo.cpp
  Interface/Distributed/RawRenderData.cpp
  Interface/Distributed/RawRenderPassData.cpp)

find_package(BLOSC)

add_library(QueryRenderer ${QUERY_RENDERER_SOURCES} ${RENDER_COMPUTE_LIBS})
target_include_directories(QueryRenderer PRIVATE ${QUERY_RENDERER_INCLUDE_DIRS} ${GFXDRIVER_INCLUDE_DIRS})
target_link_libraries(QueryRenderer ${QUERY_RENDERER_LIBS})
target_compile_definitions(QueryRenderer PRIVATE ${GFXDRIVER_DEFS})
if(ENABLE_CUDA)
  add_dependencies(QueryRenderer QueryDataThrustTargets)
else()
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
  #  from /home/chris/src/MapD/mapd-core-internal/QueryRenderer/Marks/../Scales/../Data/Transforms/Aggregate/thrust/QueryDataThrustAggregator.h:10,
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
