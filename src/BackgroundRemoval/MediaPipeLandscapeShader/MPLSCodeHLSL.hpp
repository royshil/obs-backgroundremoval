// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "MPLSLayers.hpp"

// The HLSL of MediaPipeLandscape shared by the backends that run it as HLSL: MPLSOpsEffect, through the effect parser
// of libobs, and MPLSOpsD3D11, through D3DCompile. Each backend declares the textures and VertData itself, then appends
// MPLSCodeHLSL::kFunctions and a pixel shader per pass of MPLS_HLSL_PASSES(). Include it only from those .cpp files,
// as MPLSLayers.hpp.
//
// The functions read the textures tensor, scale, tensorB, scaleB, tensorR, weights, bias, weightsE and biasE with
// Load(), and v_in.uv of a VertData. They keep to the HLSL that libobs also turns into GLSL, since the plugin runs the
// effect on OpenGL as well.

// MARK: Passes

// The call of the HLSL function of each LayerOp, as a string literal, from the shape of the layer as MPLS_LAYERS gives
// it; inputSlices is a string literal too. Each passes only the arguments its function takes.
#define MPLS_HLSL_CALL_Conv3x3Stride2(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width,       \
                                      height)                                                                          \
    "conv3x3Stride2(opos, " #inputWidth ", " #inputHeight ", " inputSlices ")"
#define MPLS_HLSL_CALL_Conv1x1(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width, height)      \
    "conv1x1(opos, " #inputWidth ", " inputSlices ")"
#define MPLS_HLSL_CALL_Conv1x1Scaled(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width,        \
                                     height)                                                                           \
    "conv1x1Scaled(opos, " #inputWidth ", " inputSlices ")"
#define MPLS_HLSL_CALL_Conv1x1Residual(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width,      \
                                       height)                                                                         \
    "conv1x1Residual(opos, " #inputWidth ", " inputSlices ")"
#define MPLS_HLSL_CALL_Conv1x1ScaledResidual(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin,       \
                                             width, height)                                                            \
    "conv1x1ScaledResidual(opos, " #inputWidth ", " inputSlices ")"
#define MPLS_HLSL_CALL_Conv1x1AddScaledB(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width,    \
                                         height)                                                                       \
    "conv1x1AddScaledB(opos, " #inputWidth ", " inputSlices ")"
#define MPLS_HLSL_CALL_Depthwise(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width, height)    \
    "depthwise(opos, " #inputWidth ", " #inputHeight ", " #kernelSize ", " #stride ", " #padBegin ")"
#define MPLS_HLSL_CALL_DepthwiseReluAddInput(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin,       \
                                             width, height)                                                            \
    "depthwiseReluAddInput(opos, " #inputWidth ", " #inputHeight ", " #kernelSize ", " #stride ", " #padBegin ")"
#define MPLS_HLSL_CALL_Resize2xConv1x1(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width,      \
                                       height)                                                                         \
    "resize2xConv1x1(opos, " #inputWidth ", " #inputHeight ", " inputSlices ")"
#define MPLS_HLSL_CALL_Resize2xConv1x1Scaled(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin,       \
                                             width, height)                                                            \
    "resize2xConv1x1Scaled(opos, " #inputWidth ", " #inputHeight ", " inputSlices ")"
#define MPLS_HLSL_CALL_ConvTranspose2x2Sigmoid(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin,     \
                                               width, height)                                                          \
    "convTranspose2x2Sigmoid(v_in, " #width ", " #height ", " #inputWidth ", " inputSlices ")"

// The pass of a layer as MPLS_LAYERS lists it: opos is the position of the fragment in its output tensor, and the
// pixel shader returns the activation of the call of its operator.
#define MPLS_HLSL_LAYER(name, op, activation, inputChannels, outputChannels, kernelSize, stride, padBegin, inputWidth, \
                        inputHeight, width, height)                                                                    \
    MPLS_HLSL_PASS(#name, "\tint3 opos = vertToPos(v_in, " #width ", " #height ", (" #outputChannels " + 3) / 4);\n"   \
                          "\treturn " #activation                                                                      \
                          "(" MPLS_HLSL_CALL_##op(inputWidth, inputHeight, "(" #inputChannels " + 3) / 4", kernelSize, \
                                                  stride, padBegin, width, height) ")"                                 \
                                                                                   ";\n")

// The HLSL functions of a kind of ReduceMean pass: the column sums, and the means of the slices in one pass.
#define MPLS_HLSL_COLUMN_SUM_Mean "columnSum"
#define MPLS_HLSL_COLUMN_SUM_MeanAddB "columnSumAddB"
#define MPLS_HLSL_SLICE_MEAN_Mean "sliceMean"
#define MPLS_HLSL_SLICE_MEAN_MeanAddB "sliceMeanAddB"

// The passes of a ReduceMean pass as MPLS_MEANS lists it, by how many it is drawn in.
#define MPLS_HLSL_MEAN_OnePass(kind, width, height, slices)                                                            \
    MPLS_HLSL_PASS(MPLS_MEAN_TECHNIQUE(kind, width, height, slices, Mean),                                             \
                   "\treturn " MPLS_HLSL_SLICE_MEAN_##kind "(v_in, " #width ", " #height ", " #slices ");\n")
#define MPLS_HLSL_MEAN_TwoPasses(kind, width, height, slices)                                                          \
    MPLS_HLSL_PASS(MPLS_MEAN_TECHNIQUE(kind, width, height, slices, ColumnSum),                                        \
                   "\treturn " MPLS_HLSL_COLUMN_SUM_##kind "(v_in, " #width ", " #height ", " #slices ");\n")          \
    MPLS_HLSL_PASS(MPLS_MEAN_TECHNIQUE(kind, width, height, slices, RowMean),                                          \
                   "\treturn rowMean(v_in, " #width ", " #height ", " #slices ");\n")
#define MPLS_HLSL_MEAN(kind, width, height, slices, passes) MPLS_HLSL_MEAN_##passes(kind, width, height, slices)

// The pass of a gate as MPLS_GATE_MLPS lists it.
#define MPLS_HLSL_GATE_MLP(reduce, expand, slices, hiddenSlices, outputSlices)                                         \
    MPLS_HLSL_PASS(MPLS_GATE_MLP_TECHNIQUE(expand),                                                                    \
                   "\treturn gateMlp(v_in, " #slices ", " #hiddenSlices ", " #outputSlices ");\n")

// Every pass of the network, as MPLS_HLSL_PASS(name, body) for each: the layers (MPLS_LAYERS), the steps of the
// ReduceMean passes (MPLS_MEANS) and the gates drawn in one pass (MPLS_GATE_MLPS). The name is a string literal, and
// the body that of a pixel shader `float4 (VertData v_in)`. Define MPLS_HLSL_PASS before expanding it.
#define MPLS_HLSL_PASSES() MPLS_LAYERS(MPLS_HLSL_LAYER) MPLS_MEANS(MPLS_HLSL_MEAN) MPLS_GATE_MLPS(MPLS_HLSL_GATE_MLP)

namespace BackgroundRemoval::MPLSDetail::MPLSCodeHLSL
{

// MARK: Functions

// The HLSL functions the passes call.
// clang-format off
inline constexpr char kFunctions[] = R"HLSL(
/*
 * Pos and Coords
 *
 * Pos
 *   A position in ML terms: int3(x, y, s), column x, row y and slice s of a tensor of C channels of
 *   W x H values (the batch size is 1). Slice s is the four channels 4s .. 4s + 3; a tensor has
 *   S = ceil(C / 4) slices, and channels past C are zero.
 * Coords
 *   The texture coordinates passed to Load(): int3(column, row, 0), where the last component is
 *   the mip level.
 * NC4HW4 layout
 *   A tensor is held in an RGBA32F texture of (S * W) x H texels: Pos (x, y, s) is at Coords
 *   (s * W + x, y, 0). Weight and bias textures have their own layouts; see
 *   Models/MediaPipeLandscape/Shader/GenerateWeights.py.
 * Fragment
 *   The render-target pixel a pixel shader computes, given by v_in.uv in [0, 1] at the pixel
 *   center. A pass draws the whole texture of its output tensor.
 */

/*
 * Every shape is fixed. Sizes are passed as literal arguments, so after inlining all loop
 * counts and tensor sizes are constants. Texels are read with Load(), as OBS's own effects do.
 */

/* MARK: Pos and Coords */

/**
 * Pos of the current fragment in the NC4HW4 texture of an output tensor of the given shape.
 * @return int3(column, row, slice)
 */
int3 vertToPos(VertData v_in, int width, int height, int slices)
{
	int tx = int(v_in.uv.x * float(width * slices));
	int y = int(v_in.uv.y * float(height));
	int s = tx / width;
	return int3(tx - s * width, y, s);
}

/**
 * Coords of a Pos in the NC4HW4 texture of a tensor of the given width.
 * A 1x1 tensor (a scale or a bias) is read at posToCoords(int3(0, 0, s), 1).
 * @return int3(column, row, 0)
 */
int3 posToCoords(int3 pos, int width)
{
	return int3(pos.z * width + pos.x, pos.y, 0);
}

/**
 * As posToCoords, with the Pos clamped into a tensor of the given size. Multiply the loaded value
 * by zeroIfPosIsOutside() to read zero padding without branches.
 * @return int3(column, row, 0)
 */
int3 posToClampedCoords(int3 pos, int width, int height)
{
	// The Metal renderer of OBS Studio splits the arguments of int3() at every comma, so they hold no calls.
	int cx = pos.z * width + clamp(pos.x, 0, width - 1);
	int cy = clamp(pos.y, 0, height - 1);
	return int3(cx, cy, 0);
}

/**
 * @return 1.0 when the Pos is inside a tensor of the given size, otherwise 0.0
 */
float zeroIfPosIsOutside(int3 pos, int width, int height)
{
	return (pos.x >= 0 && pos.x < width && pos.y >= 0 && pos.y < height) ? 1.0 : 0.0;
}

/* MARK: Activations */

float4 identity(float4 value)
{
	return value;
}

float4 relu(float4 value)
{
	return max(value, float4(0.0, 0.0, 0.0, 0.0));
}

float4 hardSwish(float4 value)
{
	return value * clamp(value / 6.0 + 0.5, 0.0, 1.0);
}

float4 sigmoid(float4 value)
{
	return 1.0 / (1.0 + exp(-value));
}

/* MARK: Operators */

/*
 * Dense layers read the 4x4 weight block of output slice so and block b at texels
 * (b * 4 .. b * 4 + 3, so); texel ci holds the weights from input channel ci of the block to the
 * four output channels of slice so, so the block is applied as four multiply-adds.
 */

/*
 * Pointwise convolution over A, which has the output's width and the given slice count.
 * Uniforms: tensor, weights, bias.
 */
float4 conv1x1(int3 opos, int width, int slices)
{
	int3 biaspos = int3(0, 0, opos.z);
	float4 sum = bias.Load(posToCoords(biaspos, 1));
	for (int si = 0; si < slices; si++) {
		int3 apos = int3(opos.x, opos.y, si);
		float4 value = tensor.Load(posToCoords(apos, width));
		int x = si * 4;
		sum += weights.Load(int3(x, opos.z, 0)) * value.x;
		sum += weights.Load(int3(x + 1, opos.z, 0)) * value.y;
		sum += weights.Load(int3(x + 2, opos.z, 0)) * value.z;
		sum += weights.Load(int3(x + 3, opos.z, 0)) * value.w;
	}
	return sum;
}

/*
 * Pointwise convolution over A scaled per channel by scale.
 * Uniforms: tensor, scale, weights, bias.
 */
float4 conv1x1Scaled(int3 opos, int width, int slices)
{
	int3 biaspos = int3(0, 0, opos.z);
	float4 sum = bias.Load(posToCoords(biaspos, 1));
	for (int si = 0; si < slices; si++) {
		int3 apos = int3(opos.x, opos.y, si);
		int3 spos = int3(0, 0, si);
		float4 value = tensor.Load(posToCoords(apos, width)) * scale.Load(posToCoords(spos, 1));
		int x = si * 4;
		sum += weights.Load(int3(x, opos.z, 0)) * value.x;
		sum += weights.Load(int3(x + 1, opos.z, 0)) * value.y;
		sum += weights.Load(int3(x + 2, opos.z, 0)) * value.z;
		sum += weights.Load(int3(x + 3, opos.z, 0)) * value.w;
	}
	return sum;
}

/*
 * Pointwise convolution over the input + B * scaleB; B has the shape of the input.
 * Uniforms: tensor, tensorB, scaleB, weights, bias.
 */
float4 conv1x1AddScaledB(int3 opos, int width, int slices)
{
	int3 biaspos = int3(0, 0, opos.z);
	float4 sum = bias.Load(posToCoords(biaspos, 1));
	for (int si = 0; si < slices; si++) {
		int3 apos = int3(opos.x, opos.y, si);
		int3 bpos = int3(opos.x, opos.y, si);
		int3 spos = int3(0, 0, si);
		float4 value = tensor.Load(posToCoords(apos, width)) +
			       tensorB.Load(posToCoords(bpos, width)) * scaleB.Load(posToCoords(spos, 1));
		int x = si * 4;
		sum += weights.Load(int3(x, opos.z, 0)) * value.x;
		sum += weights.Load(int3(x + 1, opos.z, 0)) * value.y;
		sum += weights.Load(int3(x + 2, opos.z, 0)) * value.z;
		sum += weights.Load(int3(x + 3, opos.z, 0)) * value.w;
	}
	return sum;
}

/*
 * Depthwise convolution over A of the given size.
 * Uniforms: tensor, weights, bias.
 */
float4 depthwise(int3 opos, int width, int height, int kernelSize, int stride, int padBegin)
{
	int3 biaspos = int3(0, 0, opos.z);
	float4 sum = bias.Load(posToCoords(biaspos, 1));
	for (int ky = 0; ky < kernelSize; ky++) {
		for (int kx = 0; kx < kernelSize; kx++) {
			int3 apos = int3(opos.x * stride - padBegin + kx, opos.y * stride - padBegin + ky, opos.z);
			float4 value = tensor.Load(posToClampedCoords(apos, width, height)) *
				       zeroIfPosIsOutside(apos, width, height);
			sum += value * weights.Load(int3(ky * kernelSize + kx, opos.z, 0));
		}
	}
	return sum;
}

/*
 * Sums each texel column of A of the given shape. The output is (width * slices) x 1.
 * Uniforms: tensor.
 */
float4 columnSum(VertData v_in, int width, int height, int slices)
{
	int tx = int(v_in.uv.x * float(width * slices));
	float4 sum = float4(0.0, 0.0, 0.0, 0.0);
	for (int y = 0; y < height; y++)
		sum += tensor.Load(int3(tx, y, 0));
	return sum;
}

/*
 * Sums each texel column of the input + B of the given shape. The output is (width * slices) x 1.
 * Uniforms: tensor, tensorB.
 */
float4 columnSumAddB(VertData v_in, int width, int height, int slices)
{
	int tx = int(v_in.uv.x * float(width * slices));
	float4 sum = float4(0.0, 0.0, 0.0, 0.0);
	for (int y = 0; y < height; y++)
		sum += tensor.Load(int3(tx, y, 0)) + tensorB.Load(int3(tx, y, 0));
	return sum;
}

/*
 * Averages a column-sum texture of a tensor of the given shape per slice: A is the column sums,
 * a (width * slices) x 1 texture read as a 1-row tensor of the given width. The output is slices x 1.
 * Uniforms: tensor.
 */
float4 rowMean(VertData v_in, int width, int height, int slices)
{
	int s = int(v_in.uv.x * float(slices));
	float4 sum = float4(0.0, 0.0, 0.0, 0.0);
	for (int x = 0; x < width; x++) {
		int3 apos = int3(x, 0, s);
		sum += tensor.Load(posToCoords(apos, width));
	}
	return sum / float(width * height);
}

/*
 * The mean of each slice of A of the given shape in one pass, adding as columnSum and rowMean do:
 * each texel column, then the columns. The output is slices x 1.
 * Uniforms: tensor.
 */
float4 sliceMean(VertData v_in, int width, int height, int slices)
{
	int s = int(v_in.uv.x * float(slices));
	float4 sum = float4(0.0, 0.0, 0.0, 0.0);
	for (int x = 0; x < width; x++) {
		float4 column = float4(0.0, 0.0, 0.0, 0.0);
		for (int y = 0; y < height; y++)
			column += tensor.Load(int3(s * width + x, y, 0));
		sum += column;
	}
	return sum / float(width * height);
}

/*
 * sliceMean of the input + B of the given shape.
 * Uniforms: tensor, tensorB.
 */
float4 sliceMeanAddB(VertData v_in, int width, int height, int slices)
{
	int s = int(v_in.uv.x * float(slices));
	float4 sum = float4(0.0, 0.0, 0.0, 0.0);
	for (int x = 0; x < width; x++) {
		float4 column = float4(0.0, 0.0, 0.0, 0.0);
		for (int y = 0; y < height; y++)
			column += tensor.Load(int3(s * width + x, y, 0)) + tensorB.Load(int3(s * width + x, y, 0));
		sum += column;
	}
	return sum / float(width * height);
}

/*
 * The gate on the means A, a 1x1 tensor of the given slices: the 1x1 layer reduce (weights, bias)
 * with Relu into hiddenSlices, then the 1x1 layer expand (weightsE, biasE) with Sigmoid, in one
 * pass. Each fragment, one slice of the output, evaluates all of reduce, adding as conv1x1 does.
 * Uniforms: tensor, weights, bias, weightsE, biasE.
 */
float4 gateMlp(VertData v_in, int slices, int hiddenSlices, int outputSlices)
{
	int o = int(v_in.uv.x * float(outputSlices));
	float4 sum = biasE.Load(int3(o, 0, 0));
	for (int hs = 0; hs < hiddenSlices; hs++) {
		float4 hidden = bias.Load(int3(hs, 0, 0));
		for (int si = 0; si < slices; si++) {
			float4 value = tensor.Load(int3(si, 0, 0));
			int x = si * 4;
			hidden += weights.Load(int3(x, hs, 0)) * value.x;
			hidden += weights.Load(int3(x + 1, hs, 0)) * value.y;
			hidden += weights.Load(int3(x + 2, hs, 0)) * value.z;
			hidden += weights.Load(int3(x + 3, hs, 0)) * value.w;
		}
		hidden = relu(hidden);
		int y = hs * 4;
		sum += weightsE.Load(int3(y, o, 0)) * hidden.x;
		sum += weightsE.Load(int3(y + 1, o, 0)) * hidden.y;
		sum += weightsE.Load(int3(y + 2, o, 0)) * hidden.z;
		sum += weightsE.Load(int3(y + 3, o, 0)) * hidden.w;
	}
	return sigmoid(sum);
}

/* MARK: Operators that add a tensor */

/*
 * R and A at a Pos of the output shape. The Metal renderer of OBS Studio passes the textures of a
 * function in another order than it declares them when the function reads a texture and also
 * calls a function that reads one, so the operators below read them only through calls.
 */
float4 residualAt(int3 opos, int width)
{
	return tensorR.Load(posToCoords(opos, width));
}

float4 inputAt(int3 opos, int width)
{
	return tensor.Load(posToCoords(opos, width));
}

/*
 * conv1x1, then + R of the output shape (pointwise: the output has the width of A).
 * Uniforms: tensor (the input), tensorR (the residual), weights, bias.
 */
float4 conv1x1Residual(int3 opos, int width, int slices)
{
	return conv1x1(opos, width, slices) + residualAt(opos, width);
}

/*
 * conv1x1Scaled, then + R of the output shape.
 * Uniforms: tensor (the input), tensorR (the residual), scale, weights, bias.
 */
float4 conv1x1ScaledResidual(int3 opos, int width, int slices)
{
	return conv1x1Scaled(opos, width, slices) + residualAt(opos, width);
}

/*
 * depthwise with stride 1, then Relu, then + A.
 * Uniforms: tensor, weights, bias.
 */
float4 depthwiseReluAddInput(int3 opos, int width, int height, int kernelSize, int stride, int padBegin)
{
	return relu(depthwise(opos, width, height, kernelSize, stride, padBegin)) + inputAt(opos, width);
}

/* MARK: Layers with their own shapes */

/*
 * Dense 3x3 convolution, stride 2, padding (0, 0, 1, 1), over A of the given shape.
 * Uniforms: tensor, weights, bias.
 */
float4 conv3x3Stride2(int3 opos, int width, int height, int slices)
{
	int3 biaspos = int3(0, 0, opos.z);
	float4 sum = bias.Load(posToCoords(biaspos, 1));
	for (int si = 0; si < slices; si++) {
		for (int ky = 0; ky < 3; ky++) {
			for (int kx = 0; kx < 3; kx++) {
				int3 apos = int3(opos.x * 2 + kx, opos.y * 2 + ky, si);
				float4 value = tensor.Load(posToClampedCoords(apos, width, height)) *
					       zeroIfPosIsOutside(apos, width, height);
				int x = ((si * 3 + ky) * 3 + kx) * 4;
				sum += weights.Load(int3(x, opos.z, 0)) * value.x;
				sum += weights.Load(int3(x + 1, opos.z, 0)) * value.y;
				sum += weights.Load(int3(x + 2, opos.z, 0)) * value.z;
				sum += weights.Load(int3(x + 3, opos.z, 0)) * value.w;
			}
		}
	}
	return sum;
}

/*
 * Transposed 2x2 convolution, stride 2, to one channel of an output of the given size, over A of
 * the given width and slice count.
 * Uniforms: tensor, weights, bias.
 */
float convTranspose2x2(VertData v_in, int outWidth, int outHeight, int width, int slices)
{
	int x = int(v_in.uv.x * float(outWidth));
	int y = int(v_in.uv.y * float(outHeight));
	int ix = x / 2;
	int iy = y / 2;
	int k = (y - iy * 2) * 2 + (x - ix * 2);
	int3 biaspos = int3(0, 0, 0);
	float sum = bias.Load(posToCoords(biaspos, 1)).x;
	for (int s = 0; s < slices; s++) {
		int3 apos = int3(ix, iy, s);
		sum += dot(tensor.Load(posToCoords(apos, width)), weights.Load(int3(k, s, 0)));
	}
	return sum;
}

/*
 * convTranspose2x2, then Sigmoid, as a probability in every channel but alpha.
 * Uniforms: tensor, weights, bias.
 *
 * Its variable is not named after the texture of the probability of the compositor, in the same
 * effect: libobs declares every uniform whose name a shader mentions, and Direct3D 11 then binds
 * the textures of the pass one register off (SP-00007).
 */
float4 convTranspose2x2Sigmoid(VertData v_in, int outWidth, int outHeight, int width, int slices)
{
	float foreground = 1.0 / (1.0 + exp(-convTranspose2x2(v_in, outWidth, outHeight, width, slices)));
	return float4(foreground, foreground, foreground, 1.0);
}

/* MARK: Decoder inputs: resize by 2x, then pointwise convolution */

/*
 * A of the given shape resized by 2x to the output, then pointwise convolution. The resize is
 * ONNX Resize (linear, half_pixel) for exactly 2x: per axis, 3/4 of the nearest element (opos / 2)
 * and 1/4 of the next one toward opos, clamped at the edges.
 * Uniforms: tensor, weights, bias.
 */
float4 resize2xConv1x1(int3 opos, int width, int height, int slices)
{
	int nx = opos.x / 2;
	int ny = opos.y / 2;
	int fx = clamp(nx + (opos.x - nx * 2) * 2 - 1, 0, width - 1);
	int fy = clamp(ny + (opos.y - ny * 2) * 2 - 1, 0, height - 1);
	int3 biaspos = int3(0, 0, opos.z);
	float4 sum = bias.Load(posToCoords(biaspos, 1));
	for (int si = 0; si < slices; si++) {
		int3 apos00 = int3(nx, ny, si);
		int3 apos10 = int3(fx, ny, si);
		int3 apos01 = int3(nx, fy, si);
		int3 apos11 = int3(fx, fy, si);
		float4 value = (tensor.Load(posToCoords(apos00, width)) * 0.5625 + tensor.Load(posToCoords(apos10, width)) * 0.1875 +
				tensor.Load(posToCoords(apos01, width)) * 0.1875 + tensor.Load(posToCoords(apos11, width)) * 0.0625);
		int x = si * 4;
		sum += weights.Load(int3(x, opos.z, 0)) * value.x;
		sum += weights.Load(int3(x + 1, opos.z, 0)) * value.y;
		sum += weights.Load(int3(x + 2, opos.z, 0)) * value.z;
		sum += weights.Load(int3(x + 3, opos.z, 0)) * value.w;
	}
	return sum;
}

/*
 * resize2xConv1x1, with A gated per channel by scale before the resize (final_block1_conv1, where
 * A is the head).
 * Uniforms: tensor, scale, weights, bias.
 */
float4 resize2xConv1x1Scaled(int3 opos, int width, int height, int slices)
{
	int nx = opos.x / 2;
	int ny = opos.y / 2;
	int fx = clamp(nx + (opos.x - nx * 2) * 2 - 1, 0, width - 1);
	int fy = clamp(ny + (opos.y - ny * 2) * 2 - 1, 0, height - 1);
	int3 biaspos = int3(0, 0, opos.z);
	float4 sum = bias.Load(posToCoords(biaspos, 1));
	for (int si = 0; si < slices; si++) {
		int3 apos00 = int3(nx, ny, si);
		int3 apos10 = int3(fx, ny, si);
		int3 apos01 = int3(nx, fy, si);
		int3 apos11 = int3(fx, fy, si);
		int3 spos = int3(0, 0, si);
		float4 value = (tensor.Load(posToCoords(apos00, width)) * 0.5625 + tensor.Load(posToCoords(apos10, width)) * 0.1875 +
				tensor.Load(posToCoords(apos01, width)) * 0.1875 + tensor.Load(posToCoords(apos11, width)) * 0.0625) * scale.Load(posToCoords(spos, 1));
		int x = si * 4;
		sum += weights.Load(int3(x, opos.z, 0)) * value.x;
		sum += weights.Load(int3(x + 1, opos.z, 0)) * value.y;
		sum += weights.Load(int3(x + 2, opos.z, 0)) * value.z;
		sum += weights.Load(int3(x + 3, opos.z, 0)) * value.w;
	}
	return sum;
}
)HLSL";
// clang-format on

} // namespace BackgroundRemoval::MPLSDetail::MPLSCodeHLSL
