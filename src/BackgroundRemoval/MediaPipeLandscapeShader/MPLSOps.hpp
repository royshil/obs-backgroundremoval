// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <memory>

#include <graphics/graphics.h>

/// The operators that MPLSPipeline draws with the passes of MPLSEffect, one struct each with its
/// parameters named, and the tensors and layers they read.
namespace BackgroundRemoval::MPLSOps
{

struct TextureDeleter
{
    void operator()(gs_texture_t *texture) const noexcept
    {
        gs_texture_destroy(texture);
    }
};

/// A packed tensor; see MPLSEffect.cpp for the layout.
struct Tensor
{
    std::unique_ptr<gs_texture_t, TextureDeleter> texture;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t slices = 0;
};

/// One convolution layer: an RGBA16F weight texture of weightsWidth x weightsHeight texels and
/// an RGBA16F bias texture of biasWidth x 1 texels, both listed row by row without padding as
/// IEEE half bit patterns. The effect technique for the layer has the same name. The layers are
/// defined in generated/MPLSPipeline.generated.cpp.
struct Layer final
{
    const char *name;
    const std::uint16_t *weights;
    std::uint32_t weightsWidth;
    std::uint32_t weightsHeight;
    const std::uint16_t *bias;
    std::uint32_t biasWidth;
};

/// A dense layer on A into a tensor of channels x width x height. The layer's technique fixes
/// which of the optional inputs it reads.
struct DenseOp
{
    const Layer &layer;
    const Tensor &a;
    std::uint32_t channels;
    std::uint32_t width;
    std::uint32_t height;
    /// Mul: A scaled per channel by this 1x1 tensor.
    const Tensor *scale = nullptr;
    /// Mul + Add: B, of the size of A, scaled per channel by the 1x1 tensor scaleB and added to A.
    const Tensor *b = nullptr;
    const Tensor *scaleB = nullptr;
    /// Add: a tensor of the output size added after the activation.
    const Tensor *residual = nullptr;
};

/// A depthwise layer on A into a tensor of width x height with the slices of A.
struct DepthwiseOp
{
    const Layer &layer;
    const Tensor &a;
    std::uint32_t width;
    std::uint32_t height;
};

/// ReduceMean over A, or over A + B, into a 1x1 tensor with the slices of A.
struct MeanOp
{
    const Tensor &a;
    const Tensor *b = nullptr;
};

/// ReduceMean + reduce + Relu + expand + Sigmoid: the per-channel gate of a
/// squeeze-and-excitation block on A, a 1x1 tensor with the slices of A.
struct SqueezeExcitationOp
{
    const Layer &reduce;
    const Layer &expand;
    const Tensor &a;
    /// The channels between reduce and expand.
    std::uint32_t hidden;
};

/// final_blockN: resizes low 2x to the size of skip, projects it to channels, merges skip
/// through a channel gate, then refines the result with a residual depthwise layer.
struct DecoderBlockOp
{
    const Layer &conv1;
    const Layer &conv2;
    const Layer &conv3;
    const Layer &conv4;
    const Layer &conv5;
    const Tensor &low;
    /// The per-channel scale of low, if any.
    const Tensor *lowScale = nullptr;
    const Tensor &skip;
    std::uint32_t channels;
};

/// conv_transpose + Sigmoid on A into the probability texture.
struct DeconvOp
{
    const Layer &layer;
    const Tensor &a;
};

} // namespace BackgroundRemoval::MPLSOps
