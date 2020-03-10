#!/bin/bash

SHADER_ARTIFACTS=~/shader_artifacts

VARIANT=OpenGL
#VARIANT=Vulkan

cp $SHADER_ARTIFACTS/eglMultiGpuComposite.frag.builder ./Renderer/Inputs/eglMultiGpuComposite.frag.builder
cp $SHADER_ARTIFACTS/fullScreenTriangle.vert.builder ./Renderer/Inputs/fullScreenTriangle.vert.builder
cp $SHADER_ARTIFACTS/SMAABlendingWeightCalculation.frag.builder ./Renderer/Inputs/SMAABlendingWeightCalculation.frag.builder
cp $SHADER_ARTIFACTS/SMAAEdgeDetection.frag.builder ./Renderer/Inputs/SMAAEdgeDetection.frag.builder
cp $SHADER_ARTIFACTS/SMAANeighborhoodBlending.frag.builder ./Renderer/Inputs/SMAANeighborhoodBlending.frag.builder
cp $SHADER_ARTIFACTS/SMAAPassThru.vert.builder ./Renderer/Inputs/SMAAPassThru.vert.builder
cp $SHADER_ARTIFACTS/SMAASeparateMultiSample.frag.builder ./Renderer/Inputs/SMAASeparateMultiSample.frag.builder

cp $SHADER_ARTIFACTS/eglMultiGpuComposite.frag.spv ./Renderer/Results/$VARIANT/eglMultiGpuComposite.frag.spv
cp $SHADER_ARTIFACTS/fullScreenTriangle.vert.spv ./Renderer/Results/$VARIANT/fullScreenTriangle.vert.spv
cp $SHADER_ARTIFACTS/SMAABlendingWeightCalculation.frag.spv ./Renderer/Results/$VARIANT/SMAABlendingWeightCalculation.frag.spv
cp $SHADER_ARTIFACTS/SMAAEdgeDetection.frag.spv ./Renderer/Results/$VARIANT/SMAAEdgeDetection.frag.spv
cp $SHADER_ARTIFACTS/SMAANeighborhoodBlending.frag.spv ./Renderer/Results/$VARIANT/SMAANeighborhoodBlending.frag.spv
cp $SHADER_ARTIFACTS/SMAAPassThru.vert.spv ./Renderer/Results/$VARIANT/SMAAPassThru.vert.spv
cp $SHADER_ARTIFACTS/SMAASeparateMultiSample.frag.spv ./Renderer/Results/$VARIANT/SMAASeparateMultiSample.frag.spv

cp $SHADER_ARTIFACTS/fastSymbolTemplate.frag.builder ./Manual/Inputs/fastSymbolTemplate.frag.builder
cp $SHADER_ARTIFACTS/fastSymbolTemplate.vert.builder ./Manual/Inputs/fastSymbolTemplate.vert.builder
cp $SHADER_ARTIFACTS/lineTemplate.frag.builder ./Manual/Inputs/lineTemplate.frag.builder
cp $SHADER_ARTIFACTS/lineTemplate.geom.builder ./Manual/Inputs/lineTemplate.geom.builder
cp $SHADER_ARTIFACTS/lineTemplate.vert.builder ./Manual/Inputs/lineTemplate.vert.builder
cp $SHADER_ARTIFACTS/pointTemplate.frag.builder ./Manual/Inputs/pointTemplate.frag.builder
cp $SHADER_ARTIFACTS/pointTemplate.vert.builder ./Manual/Inputs/pointTemplate.vert.builder
cp $SHADER_ARTIFACTS/polyTemplate.frag.builder ./Manual/Inputs/polyTemplate.frag.builder
cp $SHADER_ARTIFACTS/polyTemplate.vert.builder ./Manual/Inputs/polyTemplate.vert.builder

cp $SHADER_ARTIFACTS/fastSymbolTemplate.frag.spv ./Manual/Results/$VARIANT/fastSymbolTemplate.frag.spv
cp $SHADER_ARTIFACTS/fastSymbolTemplate.vert.spv ./Manual/Results/$VARIANT/fastSymbolTemplate.vert.spv
cp $SHADER_ARTIFACTS/lineTemplate.frag.spv ./Manual/Results/$VARIANT/lineTemplate.frag.spv
cp $SHADER_ARTIFACTS/lineTemplate.geom.spv ./Manual/Results/$VARIANT/lineTemplate.geom.spv
cp $SHADER_ARTIFACTS/lineTemplate.vert.spv ./Manual/Results/$VARIANT/lineTemplate.vert.spv
cp $SHADER_ARTIFACTS/pointTemplate.frag.spv ./Manual/Results/$VARIANT/pointTemplate.frag.spv
cp $SHADER_ARTIFACTS/pointTemplate.vert.spv ./Manual/Results/$VARIANT/pointTemplate.vert.spv
cp $SHADER_ARTIFACTS/polyTemplate.frag.spv ./Manual/Results/$VARIANT/polyTemplate.frag.spv
cp $SHADER_ARTIFACTS/polyTemplate.vert.spv ./Manual/Results/$VARIANT/polyTemplate.vert.spv
