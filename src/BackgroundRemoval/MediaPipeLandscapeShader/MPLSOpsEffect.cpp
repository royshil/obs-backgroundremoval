// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "MPLSOpsEffect.hpp"

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <utility>

#include <util/bmem.h>

#include "MPLSLayers.hpp"

// A pass: the pixel shader PS_<name> with the given body, and the technique <name> that draws with it. The name is a
// string literal.
#define MPLS_PASS(name, body)                                                                                          \
    "\nfloat4 PS_" name "(VertData v_in) : TARGET\n{\n" body "}\n"                                                     \
    "technique " name " { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_" name "(v_in); } }\n"

// The call of the HLSL function of each LayerOp, as a string literal, from the shape of the layer as MPLS_LAYERS gives
// it; inputSlices is a string literal too. Each passes only the arguments its function takes.
#define MPLS_CALL_Conv3x3Stride2(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width, height)    \
    "conv3x3Stride2(opos, " #inputWidth ", " #inputHeight ", " inputSlices ")"
#define MPLS_CALL_Conv1x1(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width, height)           \
    "conv1x1(opos, " #inputWidth ", " inputSlices ")"
#define MPLS_CALL_Conv1x1Scaled(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width, height)     \
    "conv1x1Scaled(opos, " #inputWidth ", " inputSlices ")"
#define MPLS_CALL_Conv1x1Residual(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width, height)   \
    "conv1x1Residual(opos, " #inputWidth ", " inputSlices ")"
#define MPLS_CALL_Conv1x1ScaledResidual(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width,     \
                                        height)                                                                        \
    "conv1x1ScaledResidual(opos, " #inputWidth ", " inputSlices ")"
#define MPLS_CALL_Conv1x1AddScaledB(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width, height) \
    "conv1x1AddScaledB(opos, " #inputWidth ", " inputSlices ")"
#define MPLS_CALL_Depthwise(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width, height)         \
    "depthwise(opos, " #inputWidth ", " #inputHeight ", " #kernelSize ", " #stride ", " #padBegin ")"
#define MPLS_CALL_DepthwiseReluAddInput(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width,     \
                                        height)                                                                        \
    "depthwiseReluAddInput(opos, " #inputWidth ", " #inputHeight ", " #kernelSize ", " #stride ", " #padBegin ")"
#define MPLS_CALL_Resize2xConv1x1(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width, height)   \
    "resize2xConv1x1(opos, " #inputWidth ", " #inputHeight ", " inputSlices ")"
#define MPLS_CALL_Resize2xConv1x1Scaled(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width,     \
                                        height)                                                                        \
    "resize2xConv1x1Scaled(opos, " #inputWidth ", " #inputHeight ", " inputSlices ")"
#define MPLS_CALL_ConvTranspose2x2Sigmoid(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width,   \
                                          height)                                                                      \
    "convTranspose2x2Sigmoid(v_in, " #width ", " #height ", " #inputWidth ", " inputSlices ")"

// The pass of a layer as MPLS_LAYERS lists it: opos is the position of the fragment in its output tensor, and the
// pixel shader returns the activation of the call of its operator.
#define MPLS_LAYER(name, op, activation, inputChannels, outputChannels, kernelSize, stride, padBegin, inputWidth,      \
                   inputHeight, width, height)                                                                         \
    MPLS_PASS(#name,                                                                                                   \
              "\tint3 opos = vertToPos(v_in, " #width ", " #height ", (" #outputChannels " + 3) / 4);\n"               \
              "\treturn " #activation "(" MPLS_CALL_##op(inputWidth, inputHeight, "(" #inputChannels " + 3) / 4",      \
                                                         kernelSize, stride, padBegin, width, height) ")"              \
                                                                                                      ";\n")

// The HLSL functions of a kind of ReduceMean pass: the column sums, and the means of the slices in one pass.
#define MPLS_COLUMN_SUM_Mean "columnSum"
#define MPLS_COLUMN_SUM_MeanAddB "columnSumAddB"
#define MPLS_SLICE_MEAN_Mean "sliceMean"
#define MPLS_SLICE_MEAN_MeanAddB "sliceMeanAddB"

// The passes of a ReduceMean pass as MPLS_MEANS lists it, by how many it is drawn in.
#define MPLS_MEAN_OnePass(kind, width, height, slices)                                                                 \
    MPLS_PASS(MPLS_MEAN_TECHNIQUE(kind, width, height, slices, Mean),                                                  \
              "\treturn " MPLS_SLICE_MEAN_##kind "(v_in, " #width ", " #height ", " #slices ");\n")
#define MPLS_MEAN_TwoPasses(kind, width, height, slices)                                                               \
    MPLS_PASS(MPLS_MEAN_TECHNIQUE(kind, width, height, slices, ColumnSum),                                             \
              "\treturn " MPLS_COLUMN_SUM_##kind "(v_in, " #width ", " #height ", " #slices ");\n")                    \
    MPLS_PASS(MPLS_MEAN_TECHNIQUE(kind, width, height, slices, RowMean),                                               \
              "\treturn rowMean(v_in, " #width ", " #height ", " #slices ");\n")
#define MPLS_MEAN(kind, width, height, slices, passes) MPLS_MEAN_##passes(kind, width, height, slices)

// The pass of a gate as MPLS_GATE_MLPS lists it.
#define MPLS_GATE_MLP(reduce, expand, slices, hiddenSlices, outputSlices)                                              \
    MPLS_PASS(MPLS_GATE_MLP_TECHNIQUE(expand),                                                                         \
              "\treturn gateMlp(v_in, " #slices ", " #hiddenSlices ", " #outputSlices ");\n")

// A pass whose pixel shader returns the expression, written in HLSL as is.
#define MPLS_SIMPLE(name, ...) MPLS_PASS(#name, "\treturn " #__VA_ARGS__ ";\n")

namespace BackgroundRemoval
{

namespace
{

// The effect source of MediaPipe Selfie Segmenter (landscape): the preamble, then a pixel shader
// and a technique per pass. The passes of the layers come from MPLS_LAYERS (MPLSLayers.hpp), named
// after the ONNX initializers (conv2_1 for conv2_1.weight). The preprocessor joins it all into one
// string literal.
// clang-format off
constexpr char kMPLSEffectCode[] = R"EFFECT(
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

uniform float4x4 ViewProj;

uniform texture2d tensor;
uniform texture2d scale;

uniform texture2d tensorB;
uniform texture2d scaleB;

uniform texture2d tensorR;
uniform texture2d weights;
uniform texture2d bias;
uniform texture2d weightsE;
uniform texture2d biasE;
uniform texture2d image;

sampler_state linearSampler {
	Filter = Linear;
	AddressU = Clamp;
	AddressV = Clamp;
};

struct VertData {
	float4 pos : POSITION;
	float2 uv : TEXCOORD0;
};

VertData VSDefault(VertData v_in)
{
	VertData vert_out;
	vert_out.pos = mul(float4(v_in.pos.xyz, 1.0), ViewProj);
	vert_out.uv = v_in.uv;
	return vert_out;
}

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
 */
float4 convTranspose2x2Sigmoid(VertData v_in, int outWidth, int outHeight, int width, int slices)
{
	float probability = 1.0 / (1.0 + exp(-convTranspose2x2(v_in, outWidth, outHeight, width, slices)));
	return float4(probability, probability, probability, 1.0);
}

/* MARK: Drawing */

/*
 * The source image, resampled to the render target; used to shrink it to the model input.
 * Uniforms: image.
 */
float4 drawImage(VertData v_in)
{
	return image.Sample(linearSampler, v_in.uv);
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
)EFFECT"
	// MARK: Layers
	MPLS_LAYERS(MPLS_LAYER)

	// MARK: ReduceMean
	MPLS_MEANS(MPLS_MEAN)

	// MARK: Gates
	MPLS_GATE_MLPS(MPLS_GATE_MLP)

	// MARK: Drawing
	MPLS_SIMPLE(Draw, drawImage(v_in));
// clang-format on

auto requireParam(gs_effect_t *effect, const char *name) -> gs_eparam_t *
{
    gs_eparam_t *const param = gs_effect_get_param_by_name(effect, name);
    if (!param)
    {
        throw MPLSEffectError(MPLSEffectError::Missing::kParameter, name);
    }
    return param;
}

} // namespace

MPLSEffect::MPLSEffect(gs_effect_t *effect)
    : effect(effect), epTensor(requireParam(effect, "tensor")), epScale(requireParam(effect, "scale")),
      epTensorB(requireParam(effect, "tensorB")), epScaleB(requireParam(effect, "scaleB")),
      epTensorR(requireParam(effect, "tensorR")), epWeights(requireParam(effect, "weights")),
      epBias(requireParam(effect, "bias")), epWeightsE(requireParam(effect, "weightsE")),
      epBiasE(requireParam(effect, "biasE")), epImage(requireParam(effect, "image"))
{
    // gs_effect_loop() draws nothing when a technique is missing. The per-layer techniques are
    // checked by MPLSOpsEffect.
    if (!gs_effect_get_technique(effect, "Draw"))
    {
        throw MPLSEffectError(MPLSEffectError::Missing::kTechnique, "Draw");
    }
}

const MPLSEffect &makeMPLSEffect()
{
    static char *s_pErrorString = nullptr;
    static gs_effect_t *s_effect = gs_effect_create(kMPLSEffectCode, "kMPLSEffectCode", &s_pErrorString);
    static std::unique_ptr<char, void (*)(void *)> s_errorString(s_pErrorString, &bfree);
    if (!s_effect)
    {
        throw std::runtime_error(s_pErrorString ? s_pErrorString : "Unknown error");
    }
    static const MPLSEffect s_mplsEffect(s_effect);
    return s_mplsEffect;
}

// MARK: - MPLSOpsEffect

namespace
{

using MPLSDetail::MPLSLayers::kGateMlps;
using MPLSDetail::MPLSLayers::kLayers;
using MPLSDetail::MPLSLayers::kLayerWeights;
using MPLSDetail::MPLSLayers::LayerTextureShape;
using MPLSDetail::MPLSLayers::LayerWeights;
using MPLSDetail::MPLSLayers::textureShapeOf;

auto toInt(std::uint32_t value) noexcept -> int
{
    return static_cast<int>(value);
}

// gs_effect_loop() draws nothing when a technique is missing, so check the names up front, and
// return the name.
auto requireTechnique(gs_effect_t *effect, const char *name) -> const char *
{
    if (!gs_effect_get_technique(effect, name))
    {
        throw MPLSEffectError(MPLSEffectError::Missing::kTechnique, name);
    }
    return name;
}

/// A ReduceMean pass of the network, over A of width x height x slices, or over A + B: the names of
/// the techniques of its steps, the mean of each slice for one drawn in one pass, or its column sums
/// and its row means for one drawn in two.
struct MeanSpec
{
    const char *mean;
    const char *columnSum;
    const char *rowMean;
    std::uint32_t width;
    std::uint32_t height;
    std::uint32_t slices;
    bool addsB;
};

#define MPLS_MEAN_SPEC_OnePass(kind, width, height, slices)                                                            \
    MPLS_MEAN_TECHNIQUE(kind, width, height, slices, Mean), nullptr, nullptr
#define MPLS_MEAN_SPEC_TwoPasses(kind, width, height, slices)                                                          \
    nullptr, MPLS_MEAN_TECHNIQUE(kind, width, height, slices, ColumnSum),                                              \
        MPLS_MEAN_TECHNIQUE(kind, width, height, slices, RowMean)
#define MPLS_MEAN_SPEC(kind, width, height, slices, passes)                                                            \
    MeanSpec{MPLS_MEAN_SPEC_##passes(kind, width, height, slices), width, height, slices,                              \
             MPLSDetail::MPLSLayers::MeanKind::kind == MPLSDetail::MPLSLayers::MeanKind::MeanAddB},

/// The ReduceMean passes, as MPLS_MEANS lists them.
constexpr MeanSpec kMeans[] = {MPLS_MEANS(MPLS_MEAN_SPEC)};

#undef MPLS_MEAN_SPEC
#undef MPLS_MEAN_SPEC_TwoPasses
#undef MPLS_MEAN_SPEC_OnePass

#define MPLS_GATE_MLP_NAME(reduce, expand, slices, hiddenSlices, outputSlices) MPLS_GATE_MLP_TECHNIQUE(expand),

/// The names of the techniques of the gates drawn in one pass, as MPLS_GATE_MLPS lists them, in the order of
/// MPLSLayers::kGateMlps.
constexpr const char *kGateMlpTechniques[] = {MPLS_GATE_MLPS(MPLS_GATE_MLP_NAME)};

#undef MPLS_GATE_MLP_NAME

static_assert(std::size(kGateMlpTechniques) == MPLSDetail::MPLSLayers::kGateMlps.size());

} // namespace

MPLSOpsEffect::MPLSOpsEffect() : effect_(makeMPLSEffect())
{
    meanPasses_.reserve(std::size(kMeans));
    for (const MeanSpec &spec : kMeans)
    {
        meanPasses_.push_back(MeanPass{
            .mean = spec.mean ? requireTechnique(effect_.effect, spec.mean) : nullptr,
            .columnSum = spec.columnSum ? requireTechnique(effect_.effect, spec.columnSum) : nullptr,
            .rowMean = spec.rowMean ? requireTechnique(effect_.effect, spec.rowMean) : nullptr,
            .width = spec.width,
            .height = spec.height,
            .slices = spec.slices,
            .addsB = spec.addsB,
        });
    }

    gateMlpTechniques_.assign(kLayers.size(), nullptr);
    for (std::size_t index = 0; index < std::size(kGateMlpTechniques); ++index)
    {
        gateMlpTechniques_[kGateMlps[index].expand] = requireTechnique(effect_.effect, kGateMlpTechniques[index]);
    }

    // One technique (named after the layer) and one weight and bias texture per layer. Weights are
    // RGBA16F, which holds them exactly; the generated arrays are rows of IEEE half texels without
    // padding, as gs_texture_create() reads them. Shaders read them as floats.
    layerTextures_.reserve(kLayers.size());
    // The lengths of the weights fit the shapes, which MPLSWeights.generated.cpp checks at compile time.
    for (std::size_t index = 0; index < kLayers.size(); ++index)
    {
        // The names are string literals, so their data is null-terminated and of static storage.
        const char *const name = kLayers[index].name.data();
        const LayerTextureShape shape = textureShapeOf(kLayers[index]);
        const LayerWeights &layerWeights = kLayerWeights[index];
        requireTechnique(effect_.effect, name);
        const auto *weightsData = reinterpret_cast<const std::uint8_t *>(layerWeights.weights.data());
        const auto *biasData = reinterpret_cast<const std::uint8_t *>(layerWeights.bias.data());
        LayerTextures &textures = layerTextures_.emplace_back();
        textures.weights.reset(
            gs_texture_create(shape.weightsWidth, shape.weightsHeight, GS_RGBA16F, 1, &weightsData, 0));
        textures.bias.reset(gs_texture_create(shape.biasWidth, 1, GS_RGBA16F, 1, &biasData, 0));
        if (!textures.weights || !textures.bias)
        {
            throw MPLSLayerError(MPLSLayerError::Reason::kWeightTexturesNotCreated, name);
        }
    }

    input_.texture.reset(gs_texture_create(kModelWidth, kModelHeight, GS_BGRA, 1, nullptr, GS_RENDER_TARGET));
    input_.width = kModelWidth;
    input_.height = kModelHeight;
    input_.slices = 1;
    // MaskCompositor only compares the foreground probability with the threshold, so 8 bits are
    // enough.
    probability_.reset(gs_texture_create(kModelWidth, kModelHeight, GS_R8, 1, nullptr, GS_RENDER_TARGET));
    if (!input_.texture || !probability_)
    {
        throw std::runtime_error("Failed to create the MediaPipeLandscape textures");
    }
}

MPLSOpsEffect::~MPLSOpsEffect() noexcept = default;

auto MPLSOpsEffect::input() const noexcept -> const Tensor &
{
    return input_;
}

void MPLSOpsEffect::beginFrame() noexcept
{
    nextTensor_ = 0;
}

void MPLSOpsEffect::drawInput(gs_texture_t *image) noexcept
{
    drawPass("Draw", input_, PassTextures{.image = image});
}

auto MPLSOpsEffect::textureOf(const Tensor *tensor) noexcept -> gs_texture_t *
{
    return tensor ? static_cast<const EffectTensor *>(tensor)->texture.get() : nullptr;
}

auto MPLSOpsEffect::allocate(std::uint32_t width, std::uint32_t height, std::uint32_t slices) -> const EffectTensor &
{
    if (nextTensor_ == tensors_.size())
    {
        EffectTensor tensor;
        tensor.texture.reset(gs_texture_create(width * slices, height, GS_RGBA32F, 1, nullptr, GS_RENDER_TARGET));
        if (!tensor.texture)
        {
            throw std::runtime_error("Failed to create a MediaPipeLandscape tensor texture");
        }
        tensor.width = width;
        tensor.height = height;
        tensor.slices = slices;
        tensors_.push_back(std::move(tensor));
    }

    const EffectTensor &tensor = tensors_[nextTensor_++];
    if (tensor.width != width || tensor.height != height || tensor.slices != slices)
    {
        throw std::logic_error("MediaPipeLandscape tensor allocation sequence changed");
    }
    return tensor;
}

auto MPLSOpsEffect::meanPass(const Layer &reader, const Tensor &a, bool addsB) const -> const MeanPass &
{
    for (const MeanPass &pass : meanPasses_)
    {
        if (pass.width == a.width && pass.height == a.height && pass.slices == a.slices && pass.addsB == addsB)
        {
            return pass;
        }
    }
    throw MPLSLayerError(MPLSLayerError::Reason::kNoMeanPassOfShape, reader.name);
}

// Draws a pass. Every texture parameter is set in the loop body, right before the draw it is for;
// the end of the loop clears them all.
void MPLSOpsEffect::draw(const char *technique, gs_texture_t *target, std::uint32_t width, std::uint32_t height,
                         const PassTextures &textures) noexcept
{
    gs_set_render_target_with_color_space(target, nullptr, GS_CS_SRGB);
    gs_ortho(0.0F, static_cast<float>(width), 0.0F, static_cast<float>(height), -100.0F, 100.0F);
    gs_set_viewport(0, 0, toInt(width), toInt(height));
    while (gs_effect_loop(effect_.effect, technique))
    {
        gs_effect_set_texture(effect_.epTensor, textures.tensor);
        gs_effect_set_texture(effect_.epScale, textures.scale);
        gs_effect_set_texture(effect_.epTensorB, textures.tensorB);
        gs_effect_set_texture(effect_.epScaleB, textures.scaleB);
        gs_effect_set_texture(effect_.epTensorR, textures.tensorR);
        gs_effect_set_texture(effect_.epWeights, textures.weights);
        gs_effect_set_texture(effect_.epBias, textures.bias);
        gs_effect_set_texture(effect_.epWeightsE, textures.weightsE);
        gs_effect_set_texture(effect_.epBiasE, textures.biasE);
        gs_effect_set_texture(effect_.epImage, textures.image);
        gs_draw_sprite(nullptr, 0, width, height);
    }
}

void MPLSOpsEffect::drawPass(const char *technique, const EffectTensor &output, const PassTextures &textures) noexcept
{
    draw(technique, output.texture.get(), output.width * output.slices, output.height, textures);
}

// The technique of a layer fixes all shapes, which MPLSNetwork has checked.
auto MPLSOpsEffect::run(const DenseOp &op) -> const Tensor &
{
    const LayerTextures &layer = layerTextures_[op.layer.index];
    const EffectTensor &output = allocate(op.layer.width, op.layer.height, op.layer.outputSlices);
    drawPass(op.layer.name, output,
             PassTextures{
                 .tensor = textureOf(&op.a),
                 .scale = textureOf(op.scale),
                 .tensorB = textureOf(op.b),
                 .scaleB = textureOf(op.scaleB),
                 .tensorR = textureOf(op.residual),
                 .weights = layer.weights.get(),
                 .bias = layer.bias.get(),
             });
    return output;
}

auto MPLSOpsEffect::run(const DepthwiseOp &op) -> const Tensor &
{
    const LayerTextures &layer = layerTextures_[op.layer.index];
    const EffectTensor &output = allocate(op.layer.width, op.layer.height, op.layer.outputSlices);
    drawPass(op.layer.name, output,
             PassTextures{.tensor = textureOf(&op.a), .weights = layer.weights.get(), .bias = layer.bias.get()});
    return output;
}

// The means of the slices of A, or of A + B, by the techniques for the shape of A (kMeans): in one pass, or the
// column sums and then the means of the rows.
auto MPLSOpsEffect::mean(const Layer &reader, const Tensor &a, const Tensor *b) -> const EffectTensor &
{
    const MeanPass &pass = meanPass(reader, a, b != nullptr);
    if (pass.mean)
    {
        const EffectTensor &output = allocate(1, 1, a.slices);
        drawPass(pass.mean, output, PassTextures{.tensor = textureOf(&a), .tensorB = textureOf(b)});
        return output;
    }

    const EffectTensor &columns = allocate(a.width * a.slices, 1, 1);
    drawPass(pass.columnSum, columns, PassTextures{.tensor = textureOf(&a), .tensorB = textureOf(b)});

    const EffectTensor &output = allocate(1, 1, a.slices);
    drawPass(pass.rowMean, output, PassTextures{.tensor = columns.texture.get()});
    return output;
}

// The means, then reduce and expand in one pass for a gate of kGateMlps, or a pass per layer for the others.
auto MPLSOpsEffect::run(const GateOp &op) -> const Tensor &
{
    const Layer &first = op.reduce ? *op.reduce : op.expand;
    const EffectTensor &means = mean(first, op.a, op.b);
    if (!op.reduce)
    {
        return run(DenseOp{.layer = op.expand, .a = means});
    }

    const char *const technique = gateMlpTechniques_[op.expand.index];
    if (!technique)
    {
        return run(DenseOp{.layer = op.expand, .a = run(DenseOp{.layer = *op.reduce, .a = means})});
    }

    const LayerTextures &reduce = layerTextures_[op.reduce->index];
    const LayerTextures &expand = layerTextures_[op.expand.index];
    const EffectTensor &output = allocate(1, 1, op.expand.outputSlices);
    drawPass(technique, output,
             PassTextures{
                 .tensor = means.texture.get(),
                 .weights = reduce.weights.get(),
                 .bias = reduce.bias.get(),
                 .weightsE = expand.weights.get(),
                 .biasE = expand.bias.get(),
             });
    return output;
}

void MPLSOpsEffect::run(const DeconvOp &op)
{
    const LayerTextures &layer = layerTextures_[op.layer.index];
    draw(op.layer.name, probability_.get(), op.layer.width, op.layer.height,
         PassTextures{.tensor = textureOf(&op.a), .weights = layer.weights.get(), .bias = layer.bias.get()});
}

} // namespace BackgroundRemoval
