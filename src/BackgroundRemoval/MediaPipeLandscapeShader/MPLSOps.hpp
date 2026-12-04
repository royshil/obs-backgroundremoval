// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <memory>

#include <graphics/graphics.h>

#include "MPLSLayerOp.hpp"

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

/// One layer of the network as it is drawn: its name, its weight and bias textures, which the
/// pipeline creates and owns, and its operator and shapes from MPLS_LAYERS, which the pipeline
/// checks every tensor it is wired to against.
struct Layer final
{
    /// The name of the layer and of the technique of its pass, of static storage.
    const char *name;
    MPLSDetail::MPLSLayers::LayerOp op;
    gs_texture_t *weights;
    gs_texture_t *bias;
    /// The shape of A, which the layer reads.
    std::uint32_t inputWidth;
    std::uint32_t inputHeight;
    std::uint32_t inputSlices;
    /// The shape of the tensor the layer writes.
    std::uint32_t width;
    std::uint32_t height;
    std::uint32_t outputSlices;
};

/// A dense layer on A into a tensor of the layer's shape. The layer's operator fixes which of the
/// optional inputs it reads, and the pipeline checks that exactly those are given.
struct DenseOp
{
    const Layer &layer;
    const Tensor &a;
    /// Mul: A scaled per channel by this 1x1 tensor.
    const Tensor *scale = nullptr;
    /// Mul + Add: B, of the size of A, scaled per channel by the 1x1 tensor scaleB and added to A.
    const Tensor *b = nullptr;
    const Tensor *scaleB = nullptr;
    /// Add: a tensor of the output size added after the activation.
    const Tensor *residual = nullptr;
};

/// A depthwise layer on A into a tensor of the layer's shape.
struct DepthwiseOp
{
    const Layer &layer;
    const Tensor &a;
};

/// ReduceMean over A, or over A + B of the shape of A, into a 1x1 tensor with the slices of A, for
/// the layer that reads it, which errors name.
struct MeanOp
{
    const Layer &reader;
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
};

/// final_blockN: resizes low 2x to the size of skip, projects it with conv1, merges skip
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
};

/// conv_transpose + Sigmoid on A into the probability texture.
struct DeconvOp
{
    const Layer &layer;
    const Tensor &a;
};

} // namespace BackgroundRemoval::MPLSOps
