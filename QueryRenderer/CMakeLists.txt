find_package(Boost COMPONENTS filesystem system regex REQUIRED QUIET)
find_package(OpenGL REQUIRED)
find_package(OpenGL_GLVND)
find_package(PNG REQUIRED)
find_package(Glog REQUIRED)

if(ENABLE_CUDA AND OpenGL_GLVND_FOUND)
  set(MAPD_OPENGL_LIBRARY ${OpenGL_GLVND_LIBRARY})
else()
  set(MAPD_OPENGL_LIBRARY ${OpenGL_GL_LIBRARY})
endif()

set(QUERY_RENDERER_LIBS ${Boost_LIBRARIES} ${MAPD_OPENGL_LIBRARY} ${PNG_LIBRARIES} ${CUDA_LIBRARIES} ${Glog_LIBRARIES} CudaMgr poly2tri muparserx)

set(QUERY_RENDERER_INCLUDE_DIRS ${Boost_INCLUDE_DIR} ${GL_INCLUDE_DIR} ${PNG_INCLUDE_DIR} ${CUDA_INCLUDE_DIR} ${Glog_INCLUDE_DIR} ThirdParty/rapidjson)

set(QUERY_RENDERER_SOURCES PngData.cpp QueryDataLayout.cpp QueryRenderManager.cpp QueryRenderer.cpp QueryRendererContext.cpp Types.cpp PerGpuData.cpp RootCache.cpp PendingRenderClosure.cpp ThriftUtils.cpp)

list(APPEND QUERY_RENDERER_SOURCES Data/BaseQueryDataTable.cpp Data/QueryDataTable.cpp Data/QueryPolyDataTable.cpp Data/QueryLineDataTable.cpp Data/QuerySourceDataTable.cpp Data/Utils.cpp Data/Types.cpp Data/Transforms/Enums.cpp Data/Transforms/Utils.cpp Data/Transforms/BaseXform.cpp Data/Transforms/AggXform.cpp Data/Transforms/AggXformOp.cpp Data/Transforms/FormulaXform.cpp Data/Transforms/FormulaXformOp.cpp Data/Transforms/XformOp.cpp)

set(QUERY_CUDA_LIBS "")
if(ENABLE_CUDA)
  find_package(CUDA REQUIRED)
  set(NVCC_BUILD_TYPE_ARGS)

  if(CMAKE_BUILD_TYPE MATCHES DEBUG)
    list(APPEND NVCC_BUILD_TYPE_ARGS -DTHRUST_DEBUG -g)
  else()
    list(APPEND NVCC_BUILD_TYPE_ARGS -O3)
  endif()

  add_custom_command(
      DEPENDS Data/Transforms/thrust/QueryDataThrustAggregator.cu
      OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/QueryDataThrustAggregator.o
      COMMAND nvcc
      ARGS
        -I ${CMAKE_SOURCE_DIR}
        -I ${glbinding_INCLUDE_DIR}
        ${MAPD_HOST_COMPILER_FLAG}
        -Xcompiler -fPIC
        -D_FORCE_INLINES
        ${MAPD_DEFINITIONS}
        -arch sm_30
        -std=c++11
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
          -arch sm_30
          -std=c++11
          -Xcudafe "--diag_suppress=code_is_unreachable --diag_suppress=declared_but_not_referenced"
          ${NVCC_BUILD_TYPE_ARGS}
          -c ${CMAKE_CURRENT_SOURCE_DIR}/Projections/Mercator/MercatorImpl.cu
        )

  list(APPEND QUERY_CUDA_LIBS ${CMAKE_CURRENT_BINARY_DIR}/QueryDataThrustAggregator.o ${CMAKE_CURRENT_BINARY_DIR}/MercatorImpl.o)
endif()

list(APPEND QUERY_RENDERER_SOURCES Utils/CudaUtils.cpp)

list(APPEND QUERY_RENDERER_SOURCES Interop/QueryBuffer.cpp)

list(APPEND QUERY_RENDERER_SOURCES Marks/BaseMark.cpp Marks/PointMark.cpp Marks/PolyMark.cpp Marks/LineMark.cpp Marks/SymbolMark.cpp Marks/RenderProperty.cpp Marks/Utils.cpp Marks/Enums.cpp Marks/shaders/lineTemplate_vert.cpp Marks/shaders/lineTemplate_geom.cpp Marks/shaders/lineTemplate_frag.cpp)

list(APPEND QUERY_RENDERER_SOURCES Rendering/QueryAccumTxPool.cpp Rendering/QueryFramebuffer.cpp Rendering/QueryIdMapPixelBuffer.cpp Rendering/QueryRenderCompositor.cpp Rendering/QueryRenderSMAAPass.cpp Rendering/QueryRenderUnpremultiplyPass.cpp Rendering/DistributedRenderBufferCompositor.cpp Rendering/shaders/shaderSource.cpp)

if(_MAPDGL_X11)
  list(APPEND QUERY_RENDERER_INCLUDE_DIRS "${X11_X11_INCLUDE_PATH}")
  list(APPEND QUERY_RENDERER_LIBS "${X11_X11_LIB}")
  list(APPEND QUERY_RENDERER_SOURCES Rendering/glx/GlxQueryRenderCompositorImpl.cpp)
elseif(_MAPDGL_EGL)
  list(APPEND QUERY_RENDERER_INCLUDE_DIRS "${EGL_INCLUDE_DIR}")
  list(APPEND QUERY_RENDERER_LIBS "${EGL_LIBRARY}")
  list(APPEND QUERY_RENDERER_SOURCES Rendering/egl/EglQueryRenderCompositorImpl.cpp)
endif()

list(APPEND QUERY_RENDERER_SOURCES Scales/Scale.cpp Scales/ScaleDomainRangeData.cpp Scales/ScaleRef.cpp Scales/Types.cpp Scales/Utils.cpp Scales/shaders/accumulatorScalePct_1stPass_vert.cpp)

list(APPEND QUERY_RENDERER_SOURCES Projections/Projection.cpp Projections/ProjectionShader.cpp Projections/Utils.cpp)
list(APPEND QUERY_RENDERER_SOURCES Utils/AnyDataType.cpp Utils/RapidJSONUtils.cpp Utils/StringUtils.cpp Utils/TimeUtils.cpp Utils/NumericUtils.cpp Utils/ShaderUtils.cpp)

find_package(BLOSC)
if(BLOSC_FOUND)
  message(STATUS "Using BLOSC compression library: ${BLOSC_LIBRARIES}")
  list(APPEND QUERY_RENDERER_INCLUDE_DIRS "${BLOSC_INCLUDE_DIRS}")
  list(APPEND QUERY_RENDERER_LIBS "${BLOSC_LIBRARIES}")
  add_definitions("-DHAVE_BLOSC")
endif()

add_library(QueryRenderer ${QUERY_RENDERER_SOURCES} ${QUERY_CUDA_LIBS})
target_include_directories(QueryRenderer PRIVATE ${QUERY_RENDERER_INCLUDE_DIRS} ${RENDERING_INCLUDE_DIRS})
target_link_libraries(QueryRenderer ${QUERY_RENDERER_LIBS})
target_compile_definitions(QueryRenderer PRIVATE ${RENDERING_DEFS})
