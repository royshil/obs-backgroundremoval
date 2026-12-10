// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "MPLSLayers.hpp"

// The GLSL of MediaPipeLandscape, ported one to one from MPLSCodeHLSL.hpp as libobs-opengl translates the HLSL: the
// same loads, in the same order, with the same sums. Tensors are RGBA32F textures in the NC4HW4 layout of
// MPLSCodeHLSL.hpp, and the weights and biases RGBA16F textures (GenerateWeights.py). Its backend, MPLSOpsOpenGL,
// declares the version, the textures, v_uv and the output itself, then appends MPLSCodeGLSL::kFunctions and a function
// pass() per pass of MPLS_GLSL_PASSES(). Include it only from that .cpp file, as MPLSLayers.hpp.
//
// The functions read the uniforms tensor, scale, tensorB, scaleB, tensorR, weights, bias, weightsE and biasE with
// load(), which reads a texel as Load() of HLSL does, and the fragment from the input v_uv.

// MARK: Passes

// The call of the GLSL function of each LayerOp, as a string literal, from the shape of the layer as MPLS_LAYERS gives
// it, as MPLS_HLSL_CALL_<op> in MPLSCodeHLSL.hpp makes it; inputSlices is a string literal too. The functions read the
// textures as uniforms and the fragment from v_uv, so they take no VertData.
#define MPLS_GLSL_CALL_Conv3x3Stride2(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width,       \
                                      height)                                                                          \
    "conv3x3Stride2(opos, " #inputWidth ", " #inputHeight ", " inputSlices ")"
#define MPLS_GLSL_CALL_Conv1x1(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width, height)      \
    "conv1x1(opos, " #inputWidth ", " inputSlices ")"
#define MPLS_GLSL_CALL_Conv1x1Scaled(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width,        \
                                     height)                                                                           \
    "conv1x1Scaled(opos, " #inputWidth ", " inputSlices ")"
#define MPLS_GLSL_CALL_Conv1x1Residual(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width,      \
                                       height)                                                                         \
    "conv1x1Residual(opos, " #inputWidth ", " inputSlices ")"
#define MPLS_GLSL_CALL_Conv1x1ScaledResidual(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin,       \
                                             width, height)                                                            \
    "conv1x1ScaledResidual(opos, " #inputWidth ", " inputSlices ")"
#define MPLS_GLSL_CALL_Conv1x1AddScaledB(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width,    \
                                         height)                                                                       \
    "conv1x1AddScaledB(opos, " #inputWidth ", " inputSlices ")"
#define MPLS_GLSL_CALL_Depthwise(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width, height)    \
    "depthwise(opos, " #inputWidth ", " #inputHeight ", " #kernelSize ", " #stride ", " #padBegin ")"
#define MPLS_GLSL_CALL_DepthwiseReluAddInput(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin,       \
                                             width, height)                                                            \
    "depthwiseReluAddInput(opos, " #inputWidth ", " #inputHeight ", " #kernelSize ", " #stride ", " #padBegin ")"
#define MPLS_GLSL_CALL_Resize2xConv1x1(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width,      \
                                       height)                                                                         \
    "resize2xConv1x1(opos, " #inputWidth ", " #inputHeight ", " inputSlices ")"
#define MPLS_GLSL_CALL_Resize2xConv1x1Scaled(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin,       \
                                             width, height)                                                            \
    "resize2xConv1x1Scaled(opos, " #inputWidth ", " #inputHeight ", " inputSlices ")"
#define MPLS_GLSL_CALL_ConvTranspose2x2Sigmoid(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin,     \
                                               width, height)                                                          \
    "convTranspose2x2Sigmoid(" #width ", " #height ", " #inputWidth ", " inputSlices ")"

// The pass of a layer as MPLS_LAYERS lists it, as MPLS_HLSL_LAYER makes it: opos is the position of the fragment in its
// output tensor, and pass() returns the activation of the call of its operator.
#define MPLS_GLSL_LAYER(name, op, activation, inputChannels, outputChannels, kernelSize, stride, padBegin, inputWidth, \
                        inputHeight, width, height)                                                                    \
    MPLS_GLSL_PASS(#name, "\tivec3 opos = vertToPos(" #width ", " #height ", (" #outputChannels " + 3) / 4);\n"        \
                          "\treturn " #activation                                                                      \
                          "(" MPLS_GLSL_CALL_##op(inputWidth, inputHeight, "(" #inputChannels " + 3) / 4", kernelSize, \
                                                  stride, padBegin, width, height) ");\n")

// The GLSL functions of a kind of ReduceMean pass: the column sums, and the means of the slices in one pass.
#define MPLS_GLSL_COLUMN_SUM_Mean "columnSum"
#define MPLS_GLSL_COLUMN_SUM_MeanAddB "columnSumAddB"
#define MPLS_GLSL_SLICE_MEAN_Mean "sliceMean"
#define MPLS_GLSL_SLICE_MEAN_MeanAddB "sliceMeanAddB"

// The passes of a ReduceMean pass as MPLS_MEANS lists it, by how many it is drawn in, as MPLS_HLSL_MEAN makes them.
#define MPLS_GLSL_MEAN_OnePass(kind, width, height, slices)                                                            \
    MPLS_GLSL_PASS(MPLS_MEAN_TECHNIQUE(kind, width, height, slices, Mean),                                             \
                   "\treturn " MPLS_GLSL_SLICE_MEAN_##kind "(" #width ", " #height ", " #slices ");\n")
#define MPLS_GLSL_MEAN_TwoPasses(kind, width, height, slices)                                                          \
    MPLS_GLSL_PASS(MPLS_MEAN_TECHNIQUE(kind, width, height, slices, ColumnSum),                                        \
                   "\treturn " MPLS_GLSL_COLUMN_SUM_##kind "(" #width ", " #height ", " #slices ");\n")                \
    MPLS_GLSL_PASS(MPLS_MEAN_TECHNIQUE(kind, width, height, slices, RowMean),                                          \
                   "\treturn rowMean(" #width ", " #height ", " #slices ");\n")
#define MPLS_GLSL_MEAN(kind, width, height, slices, passes) MPLS_GLSL_MEAN_##passes(kind, width, height, slices)

// The pass of a gate as MPLS_GATE_MLPS lists it, as MPLS_HLSL_GATE_MLP makes it.
#define MPLS_GLSL_GATE_MLP(reduce, expand, slices, hiddenSlices, outputSlices)                                         \
    MPLS_GLSL_PASS(MPLS_GATE_MLP_TECHNIQUE(expand),                                                                    \
                   "\treturn gateMlp(" #slices ", " #hiddenSlices ", " #outputSlices ");\n")

// Every pass of the network, as MPLS_GLSL_PASS(name, body) for each: the layers (MPLS_LAYERS), the steps of the
// ReduceMean passes (MPLS_MEANS) and the gates drawn in one pass (MPLS_GATE_MLPS), in the order of MPLS_HLSL_PASSES().
// The name is a string literal, and the body that of a function `vec4 pass()`. Define MPLS_GLSL_PASS before expanding
// it.
#define MPLS_GLSL_PASSES() MPLS_LAYERS(MPLS_GLSL_LAYER) MPLS_MEANS(MPLS_GLSL_MEAN) MPLS_GATE_MLPS(MPLS_GLSL_GATE_MLP)

namespace BackgroundRemoval::MPLSDetail::MPLSCodeGLSL
{

// MARK: Functions

// The GLSL functions the passes call.
// clang-format off
inline constexpr char kFunctions[] = R"GLSL(
// Load() of HLSL, as libobs-opengl translates it: the texel at Coords.
vec4 load(sampler2D t, ivec3 coords)
{
	return texelFetch(t, coords.xy, 0);
}

/* MARK: Pos and Coords */

ivec3 vertToPos(int width, int height, int slices)
{
	int tx = int(v_uv.x * float(width * slices));
	int y = int(v_uv.y * float(height));
	int s = tx / width;
	return ivec3(tx - s * width, y, s);
}

ivec3 posToCoords(ivec3 pos, int width)
{
	return ivec3(pos.z * width + pos.x, pos.y, 0);
}

ivec3 posToClampedCoords(ivec3 pos, int width, int height)
{
	int cx = pos.z * width + clamp(pos.x, 0, width - 1);
	int cy = clamp(pos.y, 0, height - 1);
	return ivec3(cx, cy, 0);
}

float zeroIfPosIsOutside(ivec3 pos, int width, int height)
{
	return (pos.x >= 0 && pos.x < width && pos.y >= 0 && pos.y < height) ? 1.0 : 0.0;
}

/* MARK: Activations */

vec4 identity(vec4 value)
{
	return value;
}

vec4 relu(vec4 value)
{
	return max(value, vec4(0.0, 0.0, 0.0, 0.0));
}

vec4 hardSwish(vec4 value)
{
	return value * clamp(value / 6.0 + 0.5, 0.0, 1.0);
}

vec4 sigmoid(vec4 value)
{
	return 1.0 / (1.0 + exp(-value));
}

/* MARK: Operators */

vec4 conv1x1(ivec3 opos, int width, int slices)
{
	ivec3 biaspos = ivec3(0, 0, opos.z);
	vec4 sum = load(bias, posToCoords(biaspos, 1));
	for (int si = 0; si < slices; si++) {
		ivec3 apos = ivec3(opos.x, opos.y, si);
		vec4 value = load(tensor, posToCoords(apos, width));
		int x = si * 4;
		sum += load(weights, ivec3(x, opos.z, 0)) * value.x;
		sum += load(weights, ivec3(x + 1, opos.z, 0)) * value.y;
		sum += load(weights, ivec3(x + 2, opos.z, 0)) * value.z;
		sum += load(weights, ivec3(x + 3, opos.z, 0)) * value.w;
	}
	return sum;
}

vec4 conv1x1Scaled(ivec3 opos, int width, int slices)
{
	ivec3 biaspos = ivec3(0, 0, opos.z);
	vec4 sum = load(bias, posToCoords(biaspos, 1));
	for (int si = 0; si < slices; si++) {
		ivec3 apos = ivec3(opos.x, opos.y, si);
		ivec3 spos = ivec3(0, 0, si);
		vec4 value = load(tensor, posToCoords(apos, width)) * load(scale, posToCoords(spos, 1));
		int x = si * 4;
		sum += load(weights, ivec3(x, opos.z, 0)) * value.x;
		sum += load(weights, ivec3(x + 1, opos.z, 0)) * value.y;
		sum += load(weights, ivec3(x + 2, opos.z, 0)) * value.z;
		sum += load(weights, ivec3(x + 3, opos.z, 0)) * value.w;
	}
	return sum;
}

vec4 conv1x1AddScaledB(ivec3 opos, int width, int slices)
{
	ivec3 biaspos = ivec3(0, 0, opos.z);
	vec4 sum = load(bias, posToCoords(biaspos, 1));
	for (int si = 0; si < slices; si++) {
		ivec3 apos = ivec3(opos.x, opos.y, si);
		ivec3 bpos = ivec3(opos.x, opos.y, si);
		ivec3 spos = ivec3(0, 0, si);
		vec4 value = load(tensor, posToCoords(apos, width)) +
			     load(tensorB, posToCoords(bpos, width)) * load(scaleB, posToCoords(spos, 1));
		int x = si * 4;
		sum += load(weights, ivec3(x, opos.z, 0)) * value.x;
		sum += load(weights, ivec3(x + 1, opos.z, 0)) * value.y;
		sum += load(weights, ivec3(x + 2, opos.z, 0)) * value.z;
		sum += load(weights, ivec3(x + 3, opos.z, 0)) * value.w;
	}
	return sum;
}

vec4 depthwise(ivec3 opos, int width, int height, int kernelSize, int stride, int padBegin)
{
	ivec3 biaspos = ivec3(0, 0, opos.z);
	vec4 sum = load(bias, posToCoords(biaspos, 1));
	for (int ky = 0; ky < kernelSize; ky++) {
		for (int kx = 0; kx < kernelSize; kx++) {
			ivec3 apos = ivec3(opos.x * stride - padBegin + kx, opos.y * stride - padBegin + ky, opos.z);
			vec4 value = load(tensor, posToClampedCoords(apos, width, height)) *
				     zeroIfPosIsOutside(apos, width, height);
			sum += value * load(weights, ivec3(ky * kernelSize + kx, opos.z, 0));
		}
	}
	return sum;
}

vec4 columnSum(int width, int height, int slices)
{
	int tx = int(v_uv.x * float(width * slices));
	vec4 sum = vec4(0.0, 0.0, 0.0, 0.0);
	for (int y = 0; y < height; y++)
		sum += load(tensor, ivec3(tx, y, 0));
	return sum;
}

vec4 columnSumAddB(int width, int height, int slices)
{
	int tx = int(v_uv.x * float(width * slices));
	vec4 sum = vec4(0.0, 0.0, 0.0, 0.0);
	for (int y = 0; y < height; y++)
		sum += load(tensor, ivec3(tx, y, 0)) + load(tensorB, ivec3(tx, y, 0));
	return sum;
}

vec4 rowMean(int width, int height, int slices)
{
	int s = int(v_uv.x * float(slices));
	vec4 sum = vec4(0.0, 0.0, 0.0, 0.0);
	for (int x = 0; x < width; x++) {
		ivec3 apos = ivec3(x, 0, s);
		sum += load(tensor, posToCoords(apos, width));
	}
	return sum / float(width * height);
}

vec4 sliceMean(int width, int height, int slices)
{
	int s = int(v_uv.x * float(slices));
	vec4 sum = vec4(0.0, 0.0, 0.0, 0.0);
	for (int x = 0; x < width; x++) {
		vec4 column = vec4(0.0, 0.0, 0.0, 0.0);
		for (int y = 0; y < height; y++)
			column += load(tensor, ivec3(s * width + x, y, 0));
		sum += column;
	}
	return sum / float(width * height);
}

vec4 sliceMeanAddB(int width, int height, int slices)
{
	int s = int(v_uv.x * float(slices));
	vec4 sum = vec4(0.0, 0.0, 0.0, 0.0);
	for (int x = 0; x < width; x++) {
		vec4 column = vec4(0.0, 0.0, 0.0, 0.0);
		for (int y = 0; y < height; y++)
			column += load(tensor, ivec3(s * width + x, y, 0)) + load(tensorB, ivec3(s * width + x, y, 0));
		sum += column;
	}
	return sum / float(width * height);
}

vec4 gateMlp(int slices, int hiddenSlices, int outputSlices)
{
	int o = int(v_uv.x * float(outputSlices));
	vec4 sum = load(biasE, ivec3(o, 0, 0));
	for (int hs = 0; hs < hiddenSlices; hs++) {
		vec4 hidden = load(bias, ivec3(hs, 0, 0));
		for (int si = 0; si < slices; si++) {
			vec4 value = load(tensor, ivec3(si, 0, 0));
			int x = si * 4;
			hidden += load(weights, ivec3(x, hs, 0)) * value.x;
			hidden += load(weights, ivec3(x + 1, hs, 0)) * value.y;
			hidden += load(weights, ivec3(x + 2, hs, 0)) * value.z;
			hidden += load(weights, ivec3(x + 3, hs, 0)) * value.w;
		}
		hidden = relu(hidden);
		int y = hs * 4;
		sum += load(weightsE, ivec3(y, o, 0)) * hidden.x;
		sum += load(weightsE, ivec3(y + 1, o, 0)) * hidden.y;
		sum += load(weightsE, ivec3(y + 2, o, 0)) * hidden.z;
		sum += load(weightsE, ivec3(y + 3, o, 0)) * hidden.w;
	}
	return sigmoid(sum);
}

/* MARK: Operators that add a tensor */

vec4 residualAt(ivec3 opos, int width)
{
	return load(tensorR, posToCoords(opos, width));
}

vec4 inputAt(ivec3 opos, int width)
{
	return load(tensor, posToCoords(opos, width));
}

vec4 conv1x1Residual(ivec3 opos, int width, int slices)
{
	return conv1x1(opos, width, slices) + residualAt(opos, width);
}

vec4 conv1x1ScaledResidual(ivec3 opos, int width, int slices)
{
	return conv1x1Scaled(opos, width, slices) + residualAt(opos, width);
}

vec4 depthwiseReluAddInput(ivec3 opos, int width, int height, int kernelSize, int stride, int padBegin)
{
	return relu(depthwise(opos, width, height, kernelSize, stride, padBegin)) + inputAt(opos, width);
}

/* MARK: Layers with their own shapes */

vec4 conv3x3Stride2(ivec3 opos, int width, int height, int slices)
{
	ivec3 biaspos = ivec3(0, 0, opos.z);
	vec4 sum = load(bias, posToCoords(biaspos, 1));
	for (int si = 0; si < slices; si++) {
		for (int ky = 0; ky < 3; ky++) {
			for (int kx = 0; kx < 3; kx++) {
				ivec3 apos = ivec3(opos.x * 2 + kx, opos.y * 2 + ky, si);
				vec4 value = load(tensor, posToClampedCoords(apos, width, height)) *
					     zeroIfPosIsOutside(apos, width, height);
				int x = ((si * 3 + ky) * 3 + kx) * 4;
				sum += load(weights, ivec3(x, opos.z, 0)) * value.x;
				sum += load(weights, ivec3(x + 1, opos.z, 0)) * value.y;
				sum += load(weights, ivec3(x + 2, opos.z, 0)) * value.z;
				sum += load(weights, ivec3(x + 3, opos.z, 0)) * value.w;
			}
		}
	}
	return sum;
}

float convTranspose2x2(int outWidth, int outHeight, int width, int slices)
{
	int x = int(v_uv.x * float(outWidth));
	int y = int(v_uv.y * float(outHeight));
	int ix = x / 2;
	int iy = y / 2;
	int k = (y - iy * 2) * 2 + (x - ix * 2);
	ivec3 biaspos = ivec3(0, 0, 0);
	float sum = load(bias, posToCoords(biaspos, 1)).x;
	for (int s = 0; s < slices; s++) {
		ivec3 apos = ivec3(ix, iy, s);
		sum += dot(load(tensor, posToCoords(apos, width)), load(weights, ivec3(k, s, 0)));
	}
	return sum;
}

vec4 convTranspose2x2Sigmoid(int outWidth, int outHeight, int width, int slices)
{
	float probability = 1.0 / (1.0 + exp(-convTranspose2x2(outWidth, outHeight, width, slices)));
	return vec4(probability, probability, probability, 1.0);
}

/* MARK: Decoder inputs: resize by 2x, then pointwise convolution */

vec4 resize2xConv1x1(ivec3 opos, int width, int height, int slices)
{
	int nx = opos.x / 2;
	int ny = opos.y / 2;
	int fx = clamp(nx + (opos.x - nx * 2) * 2 - 1, 0, width - 1);
	int fy = clamp(ny + (opos.y - ny * 2) * 2 - 1, 0, height - 1);
	ivec3 biaspos = ivec3(0, 0, opos.z);
	vec4 sum = load(bias, posToCoords(biaspos, 1));
	for (int si = 0; si < slices; si++) {
		ivec3 apos00 = ivec3(nx, ny, si);
		ivec3 apos10 = ivec3(fx, ny, si);
		ivec3 apos01 = ivec3(nx, fy, si);
		ivec3 apos11 = ivec3(fx, fy, si);
		vec4 value = (load(tensor, posToCoords(apos00, width)) * 0.5625 +
			      load(tensor, posToCoords(apos10, width)) * 0.1875 +
			      load(tensor, posToCoords(apos01, width)) * 0.1875 +
			      load(tensor, posToCoords(apos11, width)) * 0.0625);
		int x = si * 4;
		sum += load(weights, ivec3(x, opos.z, 0)) * value.x;
		sum += load(weights, ivec3(x + 1, opos.z, 0)) * value.y;
		sum += load(weights, ivec3(x + 2, opos.z, 0)) * value.z;
		sum += load(weights, ivec3(x + 3, opos.z, 0)) * value.w;
	}
	return sum;
}

vec4 resize2xConv1x1Scaled(ivec3 opos, int width, int height, int slices)
{
	int nx = opos.x / 2;
	int ny = opos.y / 2;
	int fx = clamp(nx + (opos.x - nx * 2) * 2 - 1, 0, width - 1);
	int fy = clamp(ny + (opos.y - ny * 2) * 2 - 1, 0, height - 1);
	ivec3 biaspos = ivec3(0, 0, opos.z);
	vec4 sum = load(bias, posToCoords(biaspos, 1));
	for (int si = 0; si < slices; si++) {
		ivec3 apos00 = ivec3(nx, ny, si);
		ivec3 apos10 = ivec3(fx, ny, si);
		ivec3 apos01 = ivec3(nx, fy, si);
		ivec3 apos11 = ivec3(fx, fy, si);
		ivec3 spos = ivec3(0, 0, si);
		vec4 value = (load(tensor, posToCoords(apos00, width)) * 0.5625 +
			      load(tensor, posToCoords(apos10, width)) * 0.1875 +
			      load(tensor, posToCoords(apos01, width)) * 0.1875 +
			      load(tensor, posToCoords(apos11, width)) * 0.0625) *
			     load(scale, posToCoords(spos, 1));
		int x = si * 4;
		sum += load(weights, ivec3(x, opos.z, 0)) * value.x;
		sum += load(weights, ivec3(x + 1, opos.z, 0)) * value.y;
		sum += load(weights, ivec3(x + 2, opos.z, 0)) * value.z;
		sum += load(weights, ivec3(x + 3, opos.z, 0)) * value.w;
	}
	return sum;
}

)GLSL";
// clang-format on

} // namespace BackgroundRemoval::MPLSDetail::MPLSCodeGLSL
