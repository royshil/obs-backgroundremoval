// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "MPLSOpsOpenGL.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSLayers.hpp>

// A pass: the body of the function pass() of a program named <name>, as the pixel shader PS_<name> of the technique
// <name> in MPLSOpsEffect.cpp. The name is a string literal.
#define MPLS_GL_PASS(name, body) PassSource{name, body},

// The call of the function of each LayerOp, as MPLS_CALL_<op> in MPLSOpsEffect.cpp makes it. The textures are the
// uniforms of the program.
#define MPLS_GL_CALL_Conv3x3Stride2(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width, height) \
    "conv3x3Stride2(opos, " #inputWidth ", " #inputHeight ", " inputSlices ")"
#define MPLS_GL_CALL_Conv1x1(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width, height)        \
    "conv1x1(opos, " #inputWidth ", " inputSlices ")"
#define MPLS_GL_CALL_Conv1x1Scaled(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width, height)  \
    "conv1x1Scaled(opos, " #inputWidth ", " inputSlices ")"
#define MPLS_GL_CALL_Conv1x1Residual(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width,        \
                                     height)                                                                           \
    "conv1x1Residual(opos, " #inputWidth ", " inputSlices ")"
#define MPLS_GL_CALL_Conv1x1ScaledResidual(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width,  \
                                           height)                                                                     \
    "conv1x1ScaledResidual(opos, " #inputWidth ", " inputSlices ")"
#define MPLS_GL_CALL_Conv1x1AddScaledB(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width,      \
                                       height)                                                                         \
    "conv1x1AddScaledB(opos, " #inputWidth ", " inputSlices ")"
#define MPLS_GL_CALL_Depthwise(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width, height)      \
    "depthwise(opos, " #inputWidth ", " #inputHeight ", " #kernelSize ", " #stride ", " #padBegin ")"
#define MPLS_GL_CALL_DepthwiseReluAddInput(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width,  \
                                           height)                                                                     \
    "depthwiseReluAddInput(opos, " #inputWidth ", " #inputHeight ", " #kernelSize ", " #stride ", " #padBegin ")"
#define MPLS_GL_CALL_Resize2xConv1x1(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width,        \
                                     height)                                                                           \
    "resize2xConv1x1(opos, " #inputWidth ", " #inputHeight ", " inputSlices ")"
#define MPLS_GL_CALL_Resize2xConv1x1Scaled(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin, width,  \
                                           height)                                                                     \
    "resize2xConv1x1Scaled(opos, " #inputWidth ", " #inputHeight ", " inputSlices ")"
#define MPLS_GL_CALL_ConvTranspose2x2Sigmoid(inputWidth, inputHeight, inputSlices, kernelSize, stride, padBegin,       \
                                             width, height)                                                            \
    "convTranspose2x2Sigmoid(" #width ", " #height ", " #inputWidth ", " inputSlices ")"

// The pass of a layer as MPLS_LAYERS lists it, as MPLS_LAYER in MPLSOpsEffect.cpp makes it.
#define MPLS_GL_LAYER(name, op, activation, inputChannels, outputChannels, kernelSize, stride, padBegin, inputWidth,   \
                      inputHeight, width, height)                                                                      \
    MPLS_GL_PASS(#name, "\tivec3 opos = vertToPos(" #width ", " #height ", (" #outputChannels " + 3) / 4);\n"          \
                        "\treturn " #activation                                                                        \
                        "(" MPLS_GL_CALL_##op(inputWidth, inputHeight, "(" #inputChannels " + 3) / 4", kernelSize,     \
                                              stride, padBegin, width, height) ");\n")

#define MPLS_GL_COLUMN_SUM_Mean "columnSum"
#define MPLS_GL_COLUMN_SUM_MeanAddB "columnSumAddB"
#define MPLS_GL_SLICE_MEAN_Mean "sliceMean"
#define MPLS_GL_SLICE_MEAN_MeanAddB "sliceMeanAddB"

// The passes of a ReduceMean pass as MPLS_MEANS lists it, as MPLS_MEAN in MPLSOpsEffect.cpp makes them.
#define MPLS_GL_MEAN_OnePass(kind, width, height, slices)                                                              \
    MPLS_GL_PASS(MPLS_MEAN_TECHNIQUE(kind, width, height, slices, Mean),                                               \
                 "\treturn " MPLS_GL_SLICE_MEAN_##kind "(" #width ", " #height ", " #slices ");\n")
#define MPLS_GL_MEAN_TwoPasses(kind, width, height, slices)                                                            \
    MPLS_GL_PASS(MPLS_MEAN_TECHNIQUE(kind, width, height, slices, ColumnSum),                                          \
                 "\treturn " MPLS_GL_COLUMN_SUM_##kind "(" #width ", " #height ", " #slices ");\n")                    \
    MPLS_GL_PASS(MPLS_MEAN_TECHNIQUE(kind, width, height, slices, RowMean),                                            \
                 "\treturn rowMean(" #width ", " #height ", " #slices ");\n")
#define MPLS_GL_MEAN(kind, width, height, slices, passes) MPLS_GL_MEAN_##passes(kind, width, height, slices)

// The pass of a gate as MPLS_GATE_MLPS lists it, as MPLS_GATE_MLP in MPLSOpsEffect.cpp makes it.
#define MPLS_GL_GATE_MLP(reduce, expand, slices, hiddenSlices, outputSlices)                                           \
    MPLS_GL_PASS(MPLS_GATE_MLP_TECHNIQUE(expand),                                                                      \
                 "\treturn gateMlp(" #slices ", " #hiddenSlices ", " #outputSlices ");\n")

namespace BackgroundRemoval
{

namespace
{

using MPLSDetail::MPLSLayers::kGateMlps;
using MPLSDetail::MPLSLayers::kLayers;
using MPLSDetail::MPLSLayers::kLayerWeights;
using MPLSDetail::MPLSLayers::LayerOp;
using MPLSDetail::MPLSLayers::LayerTextureShape;
using MPLSDetail::MPLSLayers::LayerWeights;
using MPLSDetail::MPLSLayers::textureShapeOf;

/// A program: its name and the body of its function pass().
struct PassSource
{
    const char *name;
    const char *body;
};

/// The vertex shader of every pass: gs_draw_sprite(), a strip of two triangles over the target, with uv 0 at its first
/// texel, row 0, and 1 at its last, so that the rows of the targets are in the order the CPU writes and reads them.
constexpr char kVertexShader[] = R"GLSL(#version 410 core
out vec2 v_uv;

void main()
{
	vec2 uv = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));
	v_uv = uv;
	gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";

// The functions of the passes, ported one to one from the HLSL of MPLSOpsEffect.cpp: the same loads, in the same
// order, with the same sums. Tensors are RGBA32F textures in the NC4HW4 layout of MPLSOpsEffect.cpp, and the weights
// and biases RGBA16F textures (GenerateWeights.py). The textures are uniforms of every program, at the units
// MPLSOpsOpenGL binds them to.
// clang-format off
constexpr char kFragmentPrelude[] = R"GLSL(#version 410 core
in vec2 v_uv;
out vec4 o_color;

uniform sampler2D tensor;
uniform sampler2D scale;
uniform sampler2D tensorB;
uniform sampler2D scaleB;
uniform sampler2D tensorR;
uniform sampler2D weights;
uniform sampler2D bias;
uniform sampler2D weightsE;
uniform sampler2D biasE;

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

vec4 pass()
{
)GLSL";

constexpr char kFragmentMain[] = R"GLSL(}

void main()
{
	o_color = pass();
}
)GLSL";

/// The programs, generated from the X-macros as MPLSOpsEffect.cpp generates its techniques.
constexpr PassSource kPasses[] = {
	// MARK: Layers
	MPLS_LAYERS(MPLS_GL_LAYER)

	// MARK: ReduceMean
	MPLS_MEANS(MPLS_GL_MEAN)

	// MARK: Gates
	MPLS_GATE_MLPS(MPLS_GL_GATE_MLP)
};
// clang-format on

/// The programs of the steps of a ReduceMean pass over A of width x height x slices, or over A + B: mean for one drawn
/// in one pass, or columnSum and rowMean for one drawn in two.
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

#define MPLS_GL_MEAN_SPEC_OnePass(kind, width, height, slices)                                                         \
    MPLS_MEAN_TECHNIQUE(kind, width, height, slices, Mean), nullptr, nullptr
#define MPLS_GL_MEAN_SPEC_TwoPasses(kind, width, height, slices)                                                       \
    nullptr, MPLS_MEAN_TECHNIQUE(kind, width, height, slices, ColumnSum),                                              \
        MPLS_MEAN_TECHNIQUE(kind, width, height, slices, RowMean)
#define MPLS_GL_MEAN_SPEC(kind, width, height, slices, passes)                                                         \
    MeanSpec{MPLS_GL_MEAN_SPEC_##passes(kind, width, height, slices), width, height, slices,                           \
             MPLSDetail::MPLSLayers::MeanKind::kind == MPLSDetail::MPLSLayers::MeanKind::MeanAddB},

/// The ReduceMean passes, as MPLS_MEANS lists them.
constexpr MeanSpec kMeans[] = {MPLS_MEANS(MPLS_GL_MEAN_SPEC)};

#undef MPLS_GL_MEAN_SPEC
#undef MPLS_GL_MEAN_SPEC_TwoPasses
#undef MPLS_GL_MEAN_SPEC_OnePass

#define MPLS_GL_GATE_MLP_NAME(reduce, expand, slices, hiddenSlices, outputSlices) MPLS_GATE_MLP_TECHNIQUE(expand),

/// The programs of the gates drawn in one pass, as MPLS_GATE_MLPS lists them, in the order of kGateMlps.
constexpr const char *kGateMlpPasses[] = {MPLS_GATE_MLPS(MPLS_GL_GATE_MLP_NAME)};

#undef MPLS_GL_GATE_MLP_NAME

static_assert(std::size(kGateMlpPasses) == kGateMlps.size());

/// The texture units of the programs, and the names of their samplers.
enum TextureUnit : GLuint
{
    kTensor = 0,
    kScale,
    kTensorB,
    kScaleB,
    kTensorR,
    kWeights,
    kBias,
    kWeightsE,
    kBiasE,
    kTextureUnitCount,
};

constexpr std::array<const char *, kTextureUnitCount> kSamplerNames = {
    "tensor", "scale", "tensorB", "scaleB", "tensorR", "weights", "bias", "weightsE", "biasE",
};

auto compileShader(GLenum type, const std::string &source, std::string_view name) -> GLuint
{
    const GLuint shader = glCreateShader(type);
    const char *const text = source.c_str();
    glShaderSource(shader, 1, &text, nullptr);
    glCompileShader(shader);
    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled != GL_TRUE)
    {
        GLint length = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
        std::string log(static_cast<std::size_t>(length > 0 ? length : 1), '\0');
        glGetShaderInfoLog(shader, length, nullptr, log.data());
        glDeleteShader(shader);
        throw std::runtime_error("Failed to compile the MediaPipeLandscape OpenGL pass " + std::string(name) + ": " +
                                 log);
    }
    return shader;
}

} // namespace

struct MPLSOpsOpenGL::Impl
{
    /// A packed tensor in an RGBA32F texture, its slices side by side, as in MPLSOpsEffect, and the framebuffer that
    /// draws into it.
    struct GLTensor final : Tensor
    {
        GLuint texture = 0;
        GLuint framebuffer = 0;
    };

    /// The weight and bias textures of a layer, and its program.
    struct LayerResources
    {
        GLuint weights = 0;
        GLuint bias = 0;
        GLuint program = 0;
    };

    /// The programs of the steps of a ReduceMean pass: mean, or 0 and columnSum and rowMean.
    struct MeanPass
    {
        MeanSpec spec;
        GLuint mean = 0;
        GLuint columnSum = 0;
        GLuint rowMean = 0;
    };

    /// The textures of one pass, one per texture unit; 0 for the ones it does not read.
    struct PassTextures
    {
        GLuint tensor = 0;
        GLuint scale = 0;
        GLuint tensorB = 0;
        GLuint scaleB = 0;
        GLuint tensorR = 0;
        GLuint weights = 0;
        GLuint bias = 0;
        GLuint weightsE = 0;
        GLuint biasE = 0;
    };

    GLuint vertexShader = 0;
    GLuint vertexArray = 0;
    /// The programs by name, as kPasses names them.
    std::unordered_map<std::string_view, GLuint> programs;
    /// Bound to the texture units that a pass does not read.
    GLuint unused = 0;
    std::vector<GLuint> textures;
    std::vector<LayerResources> layers;
    std::vector<MeanPass> means;
    /// The program of the gate drawn in one pass whose expand is the layer, indexed as kLayers, or 0.
    std::vector<GLuint> gateMlps;
    GLTensor input;
    /// The foreground probability, kModelWidth x kModelHeight in R8, as the probability texture of MPLSOpsEffect.
    GLTensor probability;
    /// Intermediate tensors in program order, as in MPLSOpsEffect.
    std::deque<GLTensor> tensors;
    std::size_t nextTensor = 0;
    bool inFrame = false;

    /// A GL_TIME_ELAPSED query around the passes of a frame. The OpenGL of macOS on Apple GPUs times only whole command
    /// buffers: GL_TIMESTAMP reads 0, and a query around one pass reads 0 for most passes, even flushed after each.
    GLuint frameQuery = 0;
    double frameMilliseconds = 0.0;

    ~Impl() noexcept
    {
        for (const GLTensor &tensor : tensors)
        {
            glDeleteFramebuffers(1, &tensor.framebuffer);
        }
        glDeleteFramebuffers(1, &probability.framebuffer);
        glDeleteTextures(static_cast<GLsizei>(textures.size()), textures.data());
        for (const auto &[name, program] : programs)
        {
            glDeleteProgram(program);
        }
        glDeleteShader(vertexShader);
        glDeleteVertexArrays(1, &vertexArray);
        glDeleteQueries(1, &frameQuery);
    }

    /// A texture of the format, read with texelFetch(), so without mipmaps or filtering, holding pixels if given.
    auto makeTexture(GLenum internalFormat, GLenum format, GLenum type, std::uint32_t width, std::uint32_t height,
                     const void *pixels = nullptr) -> GLuint
    {
        GLuint texture = 0;
        glGenTextures(1, &texture);
        textures.push_back(texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glTexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(internalFormat), static_cast<GLsizei>(width),
                     static_cast<GLsizei>(height), 0, format, type, pixels);
        glBindTexture(GL_TEXTURE_2D, 0);
        if (glGetError() != GL_NO_ERROR)
        {
            throw std::runtime_error("Failed to create a MediaPipeLandscape OpenGL texture");
        }
        return texture;
    }

    static auto makeFramebuffer(GLuint texture) -> GLuint
    {
        GLuint framebuffer = 0;
        glGenFramebuffers(1, &framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        if (status != GL_FRAMEBUFFER_COMPLETE)
        {
            throw std::runtime_error("A MediaPipeLandscape OpenGL target is incomplete");
        }
        return framebuffer;
    }

    auto makeProgram(const PassSource &source) -> GLuint
    {
        const GLuint fragmentShader =
            compileShader(GL_FRAGMENT_SHADER, std::string(kFragmentPrelude) + source.body + kFragmentMain, source.name);
        const GLuint program = glCreateProgram();
        glAttachShader(program, vertexShader);
        glAttachShader(program, fragmentShader);
        glLinkProgram(program);
        glDetachShader(program, fragmentShader);
        glDeleteShader(fragmentShader);
        GLint linked = GL_FALSE;
        glGetProgramiv(program, GL_LINK_STATUS, &linked);
        if (linked != GL_TRUE)
        {
            glDeleteProgram(program);
            throw std::runtime_error(std::string("Failed to link the MediaPipeLandscape OpenGL pass ") + source.name);
        }
        // The samplers read the texture units of their names, as the passes are drawn.
        glUseProgram(program);
        for (GLuint unit = 0; unit < kTextureUnitCount; ++unit)
        {
            const GLint location = glGetUniformLocation(program, kSamplerNames[unit]);
            if (location >= 0)
            {
                glUniform1i(location, static_cast<GLint>(unit));
            }
        }
        glUseProgram(0);
        return program;
    }

    auto program(const char *name) const -> GLuint
    {
        const auto found = programs.find(name);
        if (found == programs.end())
        {
            throw std::runtime_error(std::string("No MediaPipeLandscape OpenGL pass ") + name);
        }
        return found->second;
    }

    auto allocate(std::uint32_t width, std::uint32_t height, std::uint32_t slices) -> const GLTensor &
    {
        if (nextTensor == tensors.size())
        {
            GLTensor tensor;
            tensor.texture = makeTexture(GL_RGBA32F, GL_RGBA, GL_FLOAT, width * slices, height);
            tensor.framebuffer = makeFramebuffer(tensor.texture);
            tensor.width = width;
            tensor.height = height;
            tensor.slices = slices;
            tensors.push_back(tensor);
        }

        const GLTensor &tensor = tensors[nextTensor++];
        if (tensor.width != width || tensor.height != height || tensor.slices != slices)
        {
            throw std::logic_error("MediaPipeLandscape tensor allocation sequence changed");
        }
        return tensor;
    }

    /// Draws a pass into the whole target, as the OpenGL renderer of OBS Studio draws gs_draw_sprite(): the target
    /// bound to a framebuffer, the textures to their units, and a strip of two triangles over it.
    void draw(GLuint program, const GLTensor &target, std::uint32_t targetWidth, std::uint32_t targetHeight,
              const PassTextures &passTextures)
    {
        if (!inFrame)
        {
            throw std::logic_error("A MediaPipeLandscape pass was run outside a frame");
        }
        glBindFramebuffer(GL_FRAMEBUFFER, target.framebuffer);
        glViewport(0, 0, static_cast<GLsizei>(targetWidth), static_cast<GLsizei>(targetHeight));
        glUseProgram(program);
        const std::array<GLuint, kTextureUnitCount> bound = {
            passTextures.tensor,  passTextures.scale, passTextures.tensorB,  passTextures.scaleB, passTextures.tensorR,
            passTextures.weights, passTextures.bias,  passTextures.weightsE, passTextures.biasE,
        };
        for (GLuint unit = 0; unit < kTextureUnitCount; ++unit)
        {
            glActiveTexture(GL_TEXTURE0 + unit);
            glBindTexture(GL_TEXTURE_2D, bound[unit] ? bound[unit] : unused);
        }
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }

    void draw(GLuint program, const GLTensor &target, const PassTextures &passTextures)
    {
        draw(program, target, target.width * target.slices, target.height, passTextures);
    }

    auto meanPass(const Layer &reader, const Tensor &a, bool addsB) const -> const MeanPass &
    {
        for (const MeanPass &pass : means)
        {
            if (pass.spec.width == a.width && pass.spec.height == a.height && pass.spec.slices == a.slices &&
                pass.spec.addsB == addsB)
            {
                return pass;
            }
        }
        throw MPLSLayerError(MPLSLayerError::Reason::kNoMeanPassOfShape, reader.name);
    }

    static auto textureOf(const Tensor *tensor) noexcept -> GLuint
    {
        return tensor ? static_cast<const GLTensor *>(tensor)->texture : 0;
    }
};

MPLSOpsOpenGL::MPLSOpsOpenGL() : impl_(std::make_unique<Impl>())
{
    Impl &impl = *impl_;
    glGenVertexArrays(1, &impl.vertexArray);
    glGenQueries(1, &impl.frameQuery);
    impl.vertexShader = compileShader(GL_VERTEX_SHADER, kVertexShader, "VSDefault");
    for (const PassSource &source : kPasses)
    {
        impl.programs.emplace(source.name, impl.makeProgram(source));
    }
    const float zero[4] = {};
    impl.unused = impl.makeTexture(GL_RGBA32F, GL_RGBA, GL_FLOAT, 1, 1, zero);

    // One program and one weight and bias texture per layer. Weights are RGBA16F, which holds them exactly, as in
    // MPLSOpsEffect; the generated arrays are rows of IEEE half texels without padding.
    impl.layers.reserve(kLayers.size());
    for (std::size_t index = 0; index < kLayers.size(); ++index)
    {
        const char *const name = kLayers[index].name.data();
        const LayerTextureShape shape = textureShapeOf(kLayers[index]);
        const LayerWeights &layerWeights = kLayerWeights[index];
        Impl::LayerResources resources;
        try
        {
            resources.weights = impl.makeTexture(GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, shape.weightsWidth,
                                                 shape.weightsHeight, layerWeights.weights.data());
            resources.bias =
                impl.makeTexture(GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, shape.biasWidth, 1, layerWeights.bias.data());
        }
        catch (const std::runtime_error &)
        {
            throw MPLSLayerError(MPLSLayerError::Reason::kWeightTexturesNotCreated, name);
        }
        resources.program = impl.program(name);
        impl.layers.push_back(resources);
    }

    impl.means.reserve(std::size(kMeans));
    for (const MeanSpec &spec : kMeans)
    {
        impl.means.push_back(Impl::MeanPass{
            .spec = spec,
            .mean = spec.mean ? impl.program(spec.mean) : 0,
            .columnSum = spec.columnSum ? impl.program(spec.columnSum) : 0,
            .rowMean = spec.rowMean ? impl.program(spec.rowMean) : 0,
        });
    }

    impl.gateMlps.assign(kLayers.size(), 0);
    for (std::size_t index = 0; index < std::size(kGateMlpPasses); ++index)
    {
        impl.gateMlps[kGateMlps[index].expand] = impl.program(kGateMlpPasses[index]);
    }

    // The input is 8 bits per channel, as the BGRA render target that MPLSOpsEffect draws the frame into; the passes
    // read it as RGBA floats in [0, 1].
    impl.input.texture = impl.makeTexture(GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, kModelWidth, kModelHeight);
    impl.input.width = kModelWidth;
    impl.input.height = kModelHeight;
    impl.input.slices = 1;
    impl.probability.texture = impl.makeTexture(GL_R8, GL_RED, GL_UNSIGNED_BYTE, kModelWidth, kModelHeight);
    impl.probability.framebuffer = Impl::makeFramebuffer(impl.probability.texture);
    impl.probability.width = kModelWidth;
    impl.probability.height = kModelHeight;
    impl.probability.slices = 1;
    throwIfOpenGLError("Failed to set up the MediaPipeLandscape OpenGL passes");
}

MPLSOpsOpenGL::~MPLSOpsOpenGL() noexcept = default;

void MPLSOpsOpenGL::setInput(const std::uint8_t *rgba, std::size_t rowBytes) noexcept
{
    glBindTexture(GL_TEXTURE_2D, impl_->input.texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, static_cast<GLint>(rowBytes / 4));
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, kModelWidth, kModelHeight, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
}

auto MPLSOpsOpenGL::input() const noexcept -> const Tensor &
{
    return impl_->input;
}

void MPLSOpsOpenGL::beginFrame() noexcept
{
    Impl &impl = *impl_;
    impl.nextTensor = 0;
    impl.inFrame = true;
    glBindVertexArray(impl.vertexArray);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glBeginQuery(GL_TIME_ELAPSED, impl.frameQuery);
}

void MPLSOpsOpenGL::finish()
{
    Impl &impl = *impl_;
    if (!impl.inFrame)
    {
        throw std::logic_error("No MediaPipeLandscape frame was begun");
    }
    impl.inFrame = false;
    glEndQuery(GL_TIME_ELAPSED);
    glFinish();

    GLuint64 elapsed = 0;
    glGetQueryObjectui64v(impl.frameQuery, GL_QUERY_RESULT, &elapsed);
    impl.frameMilliseconds = static_cast<double>(elapsed) / 1e6;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    throwIfOpenGLError("OpenGL failed to run the MediaPipeLandscape passes");
}

auto MPLSOpsOpenGL::frameMilliseconds() const noexcept -> double
{
    return impl_->frameMilliseconds;
}

void MPLSOpsOpenGL::readProbability(std::uint8_t *probability, std::size_t rowBytes) const noexcept
{
    glBindFramebuffer(GL_READ_FRAMEBUFFER, impl_->probability.framebuffer);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glPixelStorei(GL_PACK_ROW_LENGTH, static_cast<GLint>(rowBytes));
    glReadPixels(0, 0, kModelWidth, kModelHeight, GL_RED, GL_UNSIGNED_BYTE, probability);
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
}

auto MPLSOpsOpenGL::probabilityTexture() const noexcept -> GLuint
{
    return impl_->probability.texture;
}

auto MPLSOpsOpenGL::run(const DenseOp &op) -> const Tensor &
{
    Impl &impl = *impl_;
    const Impl::GLTensor &output = impl.allocate(op.layer.width, op.layer.height, op.layer.outputSlices);
    const Impl::LayerResources &resources = impl.layers[op.layer.index];
    impl.draw(resources.program, output,
              Impl::PassTextures{.tensor = Impl::textureOf(&op.a),
                                 .scale = Impl::textureOf(op.scale),
                                 .tensorB = Impl::textureOf(op.b),
                                 .scaleB = Impl::textureOf(op.scaleB),
                                 .tensorR = Impl::textureOf(op.residual),
                                 .weights = resources.weights,
                                 .bias = resources.bias});
    return output;
}

auto MPLSOpsOpenGL::run(const DepthwiseOp &op) -> const Tensor &
{
    Impl &impl = *impl_;
    const Impl::GLTensor &output = impl.allocate(op.layer.width, op.layer.height, op.layer.outputSlices);
    const Impl::LayerResources &resources = impl.layers[op.layer.index];
    impl.draw(
        resources.program, output,
        Impl::PassTextures{.tensor = Impl::textureOf(&op.a), .weights = resources.weights, .bias = resources.bias});
    return output;
}

// As MPLSOpsEffect::run(const GateOp &): the means in one pass or two, then reduce and expand in one pass for a gate of
// kGateMlps, or a pass per layer for the others.
auto MPLSOpsOpenGL::run(const GateOp &op) -> const Tensor &
{
    Impl &impl = *impl_;
    const Tensor &a = op.a;
    const Impl::MeanPass &pass = impl.meanPass(op.reduce ? *op.reduce : op.expand, a, op.b != nullptr);
    const Impl::GLTensor *means = nullptr;
    if (pass.mean)
    {
        means = &impl.allocate(1, 1, a.slices);
        impl.draw(pass.mean, *means,
                  Impl::PassTextures{.tensor = Impl::textureOf(&a), .tensorB = Impl::textureOf(op.b)});
    }
    else
    {
        const Impl::GLTensor &columns = impl.allocate(a.width * a.slices, 1, 1);
        impl.draw(pass.columnSum, columns,
                  Impl::PassTextures{.tensor = Impl::textureOf(&a), .tensorB = Impl::textureOf(op.b)});
        means = &impl.allocate(1, 1, a.slices);
        impl.draw(pass.rowMean, *means, Impl::PassTextures{.tensor = columns.texture});
    }
    if (!op.reduce)
    {
        return run(DenseOp{.layer = op.expand, .a = *means});
    }

    const GLuint gateMlp = impl.gateMlps[op.expand.index];
    if (!gateMlp)
    {
        return run(DenseOp{.layer = op.expand, .a = run(DenseOp{.layer = *op.reduce, .a = *means})});
    }

    const Impl::LayerResources &reduce = impl.layers[op.reduce->index];
    const Impl::LayerResources &expand = impl.layers[op.expand.index];
    const Impl::GLTensor &output = impl.allocate(1, 1, op.expand.outputSlices);
    impl.draw(gateMlp, output,
              Impl::PassTextures{.tensor = means->texture,
                                 .weights = reduce.weights,
                                 .bias = reduce.bias,
                                 .weightsE = expand.weights,
                                 .biasE = expand.bias});
    return output;
}

void MPLSOpsOpenGL::run(const DeconvOp &op)
{
    Impl &impl = *impl_;
    const Impl::LayerResources &resources = impl.layers[op.layer.index];
    impl.draw(
        resources.program, impl.probability, kModelWidth, kModelHeight,
        Impl::PassTextures{.tensor = Impl::textureOf(&op.a), .weights = resources.weights, .bias = resources.bias});
}

} // namespace BackgroundRemoval
