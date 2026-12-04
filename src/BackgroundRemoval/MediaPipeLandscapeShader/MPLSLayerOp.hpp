// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>

/// The operators of the layers, which MPLSOps::Layer carries. Apart from MPLSLayers.hpp, which defines
/// the X-macros of the network and is included only by the .cpp files that expand them, so that the
/// headers of MPLSPipeline do not carry those macros to their includers.
namespace BackgroundRemoval::MPLSDetail::MPLSLayers
{

/// The operator of a layer: the HLSL function its pixel shader calls in MPLSEffect.cpp, which fixes
/// the textures the pass reads besides the tensor, the weights and the bias.
enum class LayerOp
{
    /// Dense 3x3 convolution, stride 2.
    Conv3x3Stride2,
    /// Pointwise convolution; the variants also read a scale, a residual, or B and its scale.
    Conv1x1,
    Conv1x1Scaled,
    Conv1x1Residual,
    Conv1x1ScaledResidual,
    Conv1x1AddScaledB,
    /// Depthwise convolution, and the one that applies Relu and adds its input.
    Depthwise,
    DepthwiseReluAddInput,
    /// Resize by 2x, then pointwise convolution; the variant scales the input first.
    Resize2xConv1x1,
    Resize2xConv1x1Scaled,
    /// Transposed 2x2 convolution, stride 2, then Sigmoid.
    ConvTranspose2x2Sigmoid,
};

/// The layout of the weights of a layer, which its operator fixes; see GenerateWeights.py.
enum class LayerKind
{
    Dense,
    Depthwise,
    Transposed,
};

constexpr auto kindOf(LayerOp op) noexcept -> LayerKind
{
    // Every operator is listed, and none by default, so that -Wswitch flags a new one.
    switch (op)
    {
    case LayerOp::Conv3x3Stride2:
    case LayerOp::Conv1x1:
    case LayerOp::Conv1x1Scaled:
    case LayerOp::Conv1x1Residual:
    case LayerOp::Conv1x1ScaledResidual:
    case LayerOp::Conv1x1AddScaledB:
    case LayerOp::Resize2xConv1x1:
    case LayerOp::Resize2xConv1x1Scaled:
        return LayerKind::Dense;
    case LayerOp::Depthwise:
    case LayerOp::DepthwiseReluAddInput:
        return LayerKind::Depthwise;
    case LayerOp::ConvTranspose2x2Sigmoid:
        return LayerKind::Transposed;
    }
    // Not reached for a valid operator.
    return LayerKind::Dense;
}

/// The textures a pass of the operator reads besides the tensor, the weights and the bias.
struct LayerInputs
{
    bool scale;
    /// B and its scale.
    bool b;
    bool residual;
};

constexpr auto inputsOf(LayerOp op) noexcept -> LayerInputs
{
    // Every operator is listed, and none by default, so that -Wswitch flags a new one.
    switch (op)
    {
    case LayerOp::Conv3x3Stride2:
    case LayerOp::Conv1x1:
    case LayerOp::Depthwise:
    case LayerOp::DepthwiseReluAddInput:
    case LayerOp::Resize2xConv1x1:
    case LayerOp::ConvTranspose2x2Sigmoid:
        return {.scale = false, .b = false, .residual = false};
    case LayerOp::Conv1x1Scaled:
    case LayerOp::Resize2xConv1x1Scaled:
        return {.scale = true, .b = false, .residual = false};
    case LayerOp::Conv1x1Residual:
        return {.scale = false, .b = false, .residual = true};
    case LayerOp::Conv1x1ScaledResidual:
        return {.scale = true, .b = false, .residual = true};
    case LayerOp::Conv1x1AddScaledB:
        return {.scale = false, .b = true, .residual = false};
    }
    // Not reached for a valid operator.
    return {.scale = false, .b = false, .residual = false};
}

} // namespace BackgroundRemoval::MPLSDetail::MPLSLayers
