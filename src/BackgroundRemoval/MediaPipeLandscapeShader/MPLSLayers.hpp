// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "MPLSLayerOp.hpp"

// The network of MediaPipeLandscape: its layers and ReduceMean passes as X-macros, and the tables built
// from them. Include it only from the .cpp files that expand them (MPLSEffect.cpp, MPLSPipeline.cpp and
// the generated weights), so that the macros do not reach the includers of MPLSPipeline.hpp.

namespace BackgroundRemoval::MPLSDetail::MPLSLayers
{

constexpr auto slicesOf(std::uint32_t channels) noexcept -> std::uint32_t
{
    return (channels + 3) / 4;
}

/// The kind of a ReduceMean pass: over A, or over A + B.
enum class MeanKind
{
    Mean,
    MeanAddB,
};

/// A layer of the network, as MPLS_LAYERS lists it. The name is also the name of the layer's technique in
/// MPLSEffect.cpp.
struct LayerSpec
{
    std::string_view name;
    LayerOp op;
    std::uint32_t inputChannels;
    std::uint32_t outputChannels;
    std::uint32_t kernelSize;
    std::uint32_t stride;
    /// The size of the tensor the layer reads; it has slicesOf(inputChannels) slices.
    std::uint32_t inputWidth;
    std::uint32_t inputHeight;
    /// The size of the tensor the layer writes; it has slicesOf(outputChannels) slices.
    std::uint32_t width;
    std::uint32_t height;
};

} // namespace BackgroundRemoval::MPLSDetail::MPLSLayers

/// The layers of the network, in the order of the model, as an X-macro: MPLS_LAYERS(X) expands
/// X(name, op, activation, inputChannels, outputChannels, kernelSize, stride, padBegin, inputWidth,
/// inputHeight, width, height) once per layer. This is the one place that gives a layer: kLayers below
/// is built from it, and MPLSEffect.cpp builds the pixel shader of each layer from it, which must be a
/// string literal and so can only be written by the preprocessor. The operator is a LayerOp, and the
/// activation the HLSL function applied to its output: identity, relu, hardSwish or sigmoid. padBegin
/// is the padding before the first column and row, read by the depthwise operators only.
// clang-format off
#define MPLS_LAYERS(X) \
    X(conv1, Conv3x3Stride2, hardSwish, 3, 16, 3, 2, 0, 256, 144, 128, 72) \
    X(conv2_1, Conv1x1, relu, 16, 16, 1, 1, 0, 128, 72, 128, 72) \
    X(conv2_2, Depthwise, relu, 16, 16, 3, 2, 0, 128, 72, 64, 36) \
    X(conv3_1, Conv1x1, relu, 16, 8, 1, 1, 0, 1, 1, 1, 1) \
    X(conv3_2, Conv1x1, sigmoid, 8, 16, 1, 1, 0, 1, 1, 1, 1) \
    X(conv3_3, Conv1x1Scaled, identity, 16, 16, 1, 1, 0, 64, 36, 64, 36) \
    X(conv4_1, Conv1x1, relu, 16, 72, 1, 1, 0, 64, 36, 64, 36) \
    X(conv4_2, Depthwise, relu, 72, 72, 3, 2, 0, 64, 36, 32, 18) \
    X(conv4_3, Conv1x1, identity, 72, 24, 1, 1, 0, 32, 18, 32, 18) \
    X(conv5_1, Conv1x1, relu, 24, 88, 1, 1, 0, 32, 18, 32, 18) \
    X(conv5_2, Depthwise, relu, 88, 88, 3, 1, 1, 32, 18, 32, 18) \
    X(conv5_3, Conv1x1Residual, identity, 88, 24, 1, 1, 0, 32, 18, 32, 18) \
    X(conv6_1, Conv1x1, hardSwish, 24, 96, 1, 1, 0, 32, 18, 32, 18) \
    X(conv6_2, Depthwise, hardSwish, 96, 96, 5, 2, 1, 32, 18, 16, 9) \
    X(sub_block1_conv1, Conv1x1, relu, 96, 24, 1, 1, 0, 1, 1, 1, 1) \
    X(sub_block1_conv2, Conv1x1, sigmoid, 24, 96, 1, 1, 0, 1, 1, 1, 1) \
    X(sub_block1_conv3, Conv1x1Scaled, identity, 96, 32, 1, 1, 0, 16, 9, 16, 9) \
    X(block1_conv1, Conv1x1, hardSwish, 32, 128, 1, 1, 0, 16, 9, 16, 9) \
    X(block1_conv2, Depthwise, hardSwish, 128, 128, 5, 1, 2, 16, 9, 16, 9) \
    X(block1_sub_block_conv1, Conv1x1, relu, 128, 32, 1, 1, 0, 1, 1, 1, 1) \
    X(block1_sub_block_conv2, Conv1x1, sigmoid, 32, 128, 1, 1, 0, 1, 1, 1, 1) \
    X(block1_sub_block_conv3, Conv1x1ScaledResidual, identity, 128, 32, 1, 1, 0, 16, 9, 16, 9) \
    X(block2_conv1, Conv1x1, hardSwish, 32, 128, 1, 1, 0, 16, 9, 16, 9) \
    X(block2_conv2, Depthwise, hardSwish, 128, 128, 5, 1, 2, 16, 9, 16, 9) \
    X(block2_sub_block_conv1, Conv1x1, relu, 128, 32, 1, 1, 0, 1, 1, 1, 1) \
    X(block2_sub_block_conv2, Conv1x1, sigmoid, 32, 128, 1, 1, 0, 1, 1, 1, 1) \
    X(block2_sub_block_conv3, Conv1x1ScaledResidual, identity, 128, 32, 1, 1, 0, 16, 9, 16, 9) \
    X(block3_conv1, Conv1x1, hardSwish, 32, 96, 1, 1, 0, 16, 9, 16, 9) \
    X(block3_conv2, Depthwise, hardSwish, 96, 96, 5, 1, 2, 16, 9, 16, 9) \
    X(block3_sub_block_conv1, Conv1x1, relu, 96, 24, 1, 1, 0, 1, 1, 1, 1) \
    X(block3_sub_block_conv2, Conv1x1, sigmoid, 24, 96, 1, 1, 0, 1, 1, 1, 1) \
    X(block3_sub_block_conv3, Conv1x1ScaledResidual, identity, 96, 32, 1, 1, 0, 16, 9, 16, 9) \
    X(block4_conv1, Conv1x1, hardSwish, 32, 96, 1, 1, 0, 16, 9, 16, 9) \
    X(block4_conv2, Depthwise, hardSwish, 96, 96, 5, 1, 2, 16, 9, 16, 9) \
    X(block4_sub_block_conv1, Conv1x1, relu, 96, 24, 1, 1, 0, 1, 1, 1, 1) \
    X(block4_sub_block_conv2, Conv1x1, sigmoid, 24, 96, 1, 1, 0, 1, 1, 1, 1) \
    X(block4_sub_block_conv3, Conv1x1ScaledResidual, identity, 96, 32, 1, 1, 0, 16, 9, 16, 9) \
    X(conv7, Conv1x1, relu, 32, 128, 1, 1, 0, 16, 9, 16, 9) \
    X(conv8, Conv1x1, sigmoid, 32, 128, 1, 1, 0, 1, 1, 1, 1) \
    X(final_block1_conv1, Resize2xConv1x1Scaled, identity, 128, 24, 1, 1, 0, 16, 9, 32, 18) \
    X(final_block1_conv2, Conv1x1, relu, 24, 24, 1, 1, 0, 1, 1, 1, 1) \
    X(final_block1_conv3, Conv1x1, sigmoid, 24, 24, 1, 1, 0, 1, 1, 1, 1) \
    X(final_block1_conv4, Conv1x1AddScaledB, relu, 24, 24, 1, 1, 0, 32, 18, 32, 18) \
    X(final_block1_conv5, DepthwiseReluAddInput, identity, 24, 24, 3, 1, 1, 32, 18, 32, 18) \
    X(final_block2_conv1, Resize2xConv1x1, identity, 24, 16, 1, 1, 0, 32, 18, 64, 36) \
    X(final_block2_conv2, Conv1x1, relu, 16, 16, 1, 1, 0, 1, 1, 1, 1) \
    X(final_block2_conv3, Conv1x1, sigmoid, 16, 16, 1, 1, 0, 1, 1, 1, 1) \
    X(final_block2_conv4, Conv1x1AddScaledB, relu, 16, 16, 1, 1, 0, 64, 36, 64, 36) \
    X(final_block2_conv5, DepthwiseReluAddInput, identity, 16, 16, 3, 1, 1, 64, 36, 64, 36) \
    X(final_block3_conv1, Resize2xConv1x1, identity, 16, 16, 1, 1, 0, 64, 36, 128, 72) \
    X(final_block3_conv2, Conv1x1, relu, 16, 16, 1, 1, 0, 1, 1, 1, 1) \
    X(final_block3_conv3, Conv1x1, sigmoid, 16, 16, 1, 1, 0, 1, 1, 1, 1) \
    X(final_block3_conv4, Conv1x1AddScaledB, relu, 16, 16, 1, 1, 0, 128, 72, 128, 72) \
    X(final_block3_conv5, DepthwiseReluAddInput, identity, 16, 16, 3, 1, 1, 128, 72, 128, 72) \
    X(conv_transpose, ConvTranspose2x2Sigmoid, identity, 16, 1, 2, 2, 0, 128, 72, 256, 144)
// clang-format on

/// The ReduceMean passes of the network, as an X-macro: MPLS_MEANS(X) expands X(kind, width, height,
/// slices) once per pass, over A of width x height x slices for kind Mean, and over A + B of that shape
/// for kind MeanAddB. MPLSEffect.cpp builds the techniques of the passes from it, and MPLSPipeline.cpp
/// looks them up by MPLS_MEAN_TECHNIQUE.
// clang-format off
#define MPLS_MEANS(X) \
    X(Mean, 64, 36, 4) \
    X(Mean, 16, 9, 24) \
    X(Mean, 16, 9, 32) \
    X(Mean, 16, 9, 8) \
    X(MeanAddB, 32, 18, 6) \
    X(MeanAddB, 64, 36, 4) \
    X(MeanAddB, 128, 72, 4)
// clang-format on

/// The name of the technique of a step of a ReduceMean pass, ColumnSum or RowMean, as a string literal:
/// Mean_64x36x4_ColumnSum.
#define MPLS_MEAN_TECHNIQUE(kind, width, height, slices, step) #kind "_" #width "x" #height "x" #slices "_" #step

namespace BackgroundRemoval::MPLSDetail::MPLSLayers
{

/// Returns the layers, after checking at compile time that the shape of each fits its operator.
template <std::size_t N>
consteval auto checkedLayers(const std::array<LayerSpec, N> &layers) -> std::array<LayerSpec, N>
{
    for (const LayerSpec &layer : layers)
    {
        const auto strided = [&layer](std::uint32_t input) { return (input + layer.stride - 1) / layer.stride; };
        bool fits = true;
        switch (layer.op)
        {
        case LayerOp::Conv3x3Stride2:
            fits = layer.kernelSize == 3 && layer.stride == 2;
            break;
        case LayerOp::Conv1x1:
        case LayerOp::Conv1x1Scaled:
        case LayerOp::Conv1x1Residual:
        case LayerOp::Conv1x1ScaledResidual:
        case LayerOp::Conv1x1AddScaledB:
            fits = layer.kernelSize == 1 && layer.stride == 1;
            break;
        case LayerOp::Depthwise:
            fits = layer.inputChannels == layer.outputChannels;
            break;
        case LayerOp::DepthwiseReluAddInput:
            fits = layer.inputChannels == layer.outputChannels && layer.stride == 1;
            break;
        case LayerOp::Resize2xConv1x1:
        case LayerOp::Resize2xConv1x1Scaled:
            fits = layer.kernelSize == 1 && layer.stride == 1 && layer.width == layer.inputWidth * 2 &&
                   layer.height == layer.inputHeight * 2;
            break;
        case LayerOp::ConvTranspose2x2Sigmoid:
            fits = layer.kernelSize == 2 && layer.stride == 2 && layer.outputChannels == 1 &&
                   layer.width == layer.inputWidth * 2 && layer.height == layer.inputHeight * 2;
            break;
        }
        const bool resizes = layer.op == LayerOp::Resize2xConv1x1 || layer.op == LayerOp::Resize2xConv1x1Scaled ||
                             layer.op == LayerOp::ConvTranspose2x2Sigmoid;
        if (!fits ||
            (!resizes && (layer.width != strided(layer.inputWidth) || layer.height != strided(layer.inputHeight))))
        {
            throw "A MediaPipeLandscape layer has a shape that does not fit its operator";
        }
    }
    return layers;
}

#define MPLS_LAYER_SPEC(name, op, activation, inputChannels, outputChannels, kernelSize, stride, padBegin, inputWidth, \
                        inputHeight, width, height)                                                                    \
    LayerSpec{#name,  LayerOp::op, inputChannels, outputChannels, kernelSize,                                          \
              stride, inputWidth,  inputHeight,   width,          height},

/// The layers of the network, in the order of the model.
inline constexpr auto kLayers = checkedLayers(std::to_array<LayerSpec>({MPLS_LAYERS(MPLS_LAYER_SPEC)}));

#undef MPLS_LAYER_SPEC

/// The name of a layer as a template argument, as in kLayer<"conv1"> in MPLSPipeline.cpp.
template <std::size_t N> struct LayerName
{
    // An array of N, so that a string literal converts to it.
    char chars[N]{};

    // Implicit, so that a string literal converts to it.
    consteval LayerName(const char (&name)[N]) // NOLINT(google-explicit-constructor)
    {
        for (std::size_t index = 0; index < N; ++index)
        {
            chars[index] = name[index];
        }
    }

    [[nodiscard]] consteval auto view() const -> std::string_view
    {
        return {chars, N - 1};
    }
};

/// The index of the layer in kLayers. A name that is not in kLayers does not compile.
consteval auto layerIndex(std::string_view name) -> std::size_t
{
    for (std::size_t index = 0; index < kLayers.size(); ++index)
    {
        if (kLayers[index].name == name)
        {
            return index;
        }
    }
    throw "No such MediaPipeLandscape layer";
}

/// The shapes of the weight and bias textures of a layer, in texels; see
/// Models/MediaPipeLandscape/Shader/GenerateWeights.py for the layouts.
struct LayerTextureShape
{
    std::uint32_t weightsWidth;
    std::uint32_t weightsHeight;
    std::uint32_t biasWidth;
};

constexpr auto textureShapeOf(const LayerSpec &layer) noexcept -> LayerTextureShape
{
    const std::uint32_t taps = layer.kernelSize * layer.kernelSize;
    const std::uint32_t biasWidth = slicesOf(layer.outputChannels);
    if (kindOf(layer.op) == LayerKind::Dense)
    {
        return {slicesOf(layer.inputChannels) * taps * 4, slicesOf(layer.outputChannels), biasWidth};
    }
    return {taps, slicesOf(layer.inputChannels), biasWidth};
}

/// The weights and bias of one layer: the texels of an RGBA16F weight texture and an RGBA16F bias
/// texture, listed row by row without padding as IEEE half bit patterns, four per texel.
struct LayerWeights final
{
    std::span<const std::uint16_t> weights;
    std::span<const std::uint16_t> bias;
};

using AllLayerWeights = std::array<LayerWeights, kLayers.size()>;

/// Returns the weights of every layer, after checking at compile time that each layer has weights
/// and that their lengths fit the shapes of its textures.
consteval auto checkedLayerWeights(const AllLayerWeights &weights) -> AllLayerWeights
{
    for (std::size_t index = 0; index < kLayers.size(); ++index)
    {
        const LayerTextureShape shape = textureShapeOf(kLayers[index]);
        if (weights[index].weights.size() != std::size_t{shape.weightsWidth} * shape.weightsHeight * 4 ||
            weights[index].bias.size() != std::size_t{shape.biasWidth} * 4)
        {
            throw "MediaPipeLandscape layer weights missing or of another shape";
        }
    }
    return weights;
}

/// The weights of the layers, indexed as kLayers. Defined in generated/MPLSWeights.generated.cpp by
/// Models/MediaPipeLandscape/Shader/GenerateWeights.py.
extern const AllLayerWeights kLayerWeights;

} // namespace BackgroundRemoval::MPLSDetail::MPLSLayers
