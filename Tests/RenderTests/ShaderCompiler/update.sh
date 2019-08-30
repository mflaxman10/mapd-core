#!/bin/bash

SHADER_ARTIFACTS=~/shader_artifacts

cp $SHADER_ARTIFACTS/lineTemplate.geom.spv ./Manual/Results/lineTemplate.geom.spv
cp $SHADER_ARTIFACTS/fastSymbolTemplate.vert.spv ./Manual/Results/fastSymbolTemplate.vert.spv
cp $SHADER_ARTIFACTS/lineTemplate.frag.spv ./Manual/Results/lineTemplate.frag.spv
cp $SHADER_ARTIFACTS/polyTemplate.vert.spv ./Manual/Results/polyTemplate.vert.spv
cp $SHADER_ARTIFACTS/lineTemplate.vert.spv ./Manual/Results/lineTemplate.vert.spv
cp $SHADER_ARTIFACTS/pointTemplate.vert.spv ./Manual/Results/pointTemplate.vert.spv
cp $SHADER_ARTIFACTS/fastSymbolTemplate.frag.spv ./Manual/Results/fastSymbolTemplate.frag.spv
cp $SHADER_ARTIFACTS/polyTemplate.frag.spv ./Manual/Results/polyTemplate.frag.spv
cp $SHADER_ARTIFACTS/pointTemplate.frag.spv ./Manual/Results/pointTemplate.frag.spv

cp $SHADER_ARTIFACTS/pointTemplate.frag.builder ./Manual/Inputs/pointTemplate.frag.builder
cp $SHADER_ARTIFACTS/lineTemplate.vert.builder ./Manual/Inputs/lineTemplate.vert.builder
cp $SHADER_ARTIFACTS/polyTemplate.frag.builder ./Manual/Inputs/polyTemplate.frag.builder
cp $SHADER_ARTIFACTS/fastSymbolTemplate.vert.builder ./Manual/Inputs/fastSymbolTemplate.vert.builder
cp $SHADER_ARTIFACTS/fastSymbolTemplate.frag.builder ./Manual/Inputs/fastSymbolTemplate.frag.builder
cp $SHADER_ARTIFACTS/lineTemplate.frag.builder ./Manual/Inputs/lineTemplate.frag.builder
cp $SHADER_ARTIFACTS/lineTemplate.geom.builder ./Manual/Inputs/lineTemplate.geom.builder
cp $SHADER_ARTIFACTS/pointTemplate.vert.builder ./Manual/Inputs/pointTemplate.vert.builder
cp $SHADER_ARTIFACTS/polyTemplate.vert.builder ./Manual/Inputs/polyTemplate.vert.builder

cp $SHADER_ARTIFACTS/SMAAPassThru.vert.spv ./Renderer/Results/SMAAPassThru.vert.spv
cp $SHADER_ARTIFACTS/fullScreenTriangle.vert.spv ./Renderer/Results/fullScreenTriangle.vert.spv
cp $SHADER_ARTIFACTS/SMAABlendingWeightCalculation.frag.spv ./Renderer/Results/SMAABlendingWeightCalculation.frag.spv
cp $SHADER_ARTIFACTS/eglMultiGpuComposite.frag.spv ./Renderer/Results/eglMultiGpuComposite.frag.spv
cp $SHADER_ARTIFACTS/SMAASeparateMultiSample.frag.spv ./Renderer/Results/SMAASeparateMultiSample.frag.spv
cp $SHADER_ARTIFACTS/SMAAEdgeDetection.frag.spv ./Renderer/Results/SMAAEdgeDetection.frag.spv
cp $SHADER_ARTIFACTS/SMAANeighborhoodBlending.frag.spv ./Renderer/Results/SMAANeighborhoodBlending.frag.spv

cp $SHADER_ARTIFACTS/SMAABlendingWeightCalculation.frag.builder ./Renderer/Inputs/SMAABlendingWeightCalculation.frag.builder
cp $SHADER_ARTIFACTS/SMAAPassThru.vert.builder ./Renderer/Inputs/SMAAPassThru.vert.builder
cp $SHADER_ARTIFACTS/eglMultiGpuComposite.frag.builder ./Renderer/Inputs/eglMultiGpuComposite.frag.builder
cp $SHADER_ARTIFACTS/SMAANeighborhoodBlending.frag.builder ./Renderer/Inputs/SMAANeighborhoodBlending.frag.builder
cp $SHADER_ARTIFACTS/fullScreenTriangle.vert.builder ./Renderer/Inputs/fullScreenTriangle.vert.builder
cp $SHADER_ARTIFACTS/SMAASeparateMultiSample.frag.builder ./Renderer/Inputs/SMAASeparateMultiSample.frag.builder
cp $SHADER_ARTIFACTS/SMAAEdgeDetection.frag.builder ./Renderer/Inputs/SMAAEdgeDetection.frag.builder
