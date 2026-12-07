// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "MPLSNetwork.hpp"

#include <cstddef>
#include <cstdint>

#include "MPLSLayers.hpp"
#include "MPLSOps.hpp"

namespace BackgroundRemoval
{

namespace
{

using MPLSDetail::MPLSLayers::inputsOf;
using MPLSDetail::MPLSLayers::kindOf;
using MPLSDetail::MPLSLayers::kLayers;
using MPLSDetail::MPLSLayers::LayerInputs;
using MPLSDetail::MPLSLayers::LayerKind;
using MPLSDetail::MPLSLayers::LayerSpec;
using MPLSDetail::MPLSLayers::slicesOf;
using Tensor = MPLSOps::Tensor;
using Layer = MPLSOps::Layer;
using DenseOp = MPLSOps::DenseOp;
using DepthwiseOp = MPLSOps::DepthwiseOp;
using DeconvOp = MPLSOps::DeconvOp;
using GateOp = MPLSOps::GateOp;
using MPLSDetail::MPLSLayers::LayerOp;

/// The index of the layer of the name in kLayers and in MPLSNetwork::layers_, as in layers_[kLayer<"conv1">]. A name
/// that is not in kLayers does not compile.
template <MPLSDetail::MPLSLayers::LayerName Name>
constexpr std::size_t kLayer = MPLSDetail::MPLSLayers::layerIndex(Name.view());

// The network reads the input of the backend, and writes its output with the last layer.
static_assert(kLayers[kLayer<"conv1">].inputWidth == MPLSOps::kModelWidth &&
              kLayers[kLayer<"conv1">].inputHeight == MPLSOps::kModelHeight &&
              slicesOf(kLayers[kLayer<"conv1">].inputChannels) == 1);
static_assert(kLayers[kLayer<"conv_transpose">].width == MPLSOps::kModelWidth &&
              kLayers[kLayer<"conv_transpose">].height == MPLSOps::kModelHeight);

auto hasShape(const Tensor &tensor, std::uint32_t width, std::uint32_t height, std::uint32_t slices) noexcept -> bool
{
    return tensor.width == width && tensor.height == height && tensor.slices == slices;
}

/// Whether an optional input is given exactly when the layer reads it, and then of the shape it reads.
auto fitsOptional(const Tensor *tensor, bool reads, std::uint32_t width, std::uint32_t height,
                  std::uint32_t slices) noexcept -> bool
{
    return reads ? tensor && hasShape(*tensor, width, height, slices) : !tensor;
}

/// Throws unless A is of the shape that the layer reads, and the layer has weights of the kind.
void requireInput(const Layer &layer, LayerKind kind, const Tensor &a)
{
    if (kindOf(layer.op) != kind || !hasShape(a, layer.inputWidth, layer.inputHeight, layer.inputSlices))
    {
        throw MPLSLayerError(MPLSLayerError::Reason::kWiredToOtherInputs, layer.name);
    }
}

} // namespace

MPLSNetwork::MPLSNetwork(MPLSOps &ops) : ops_(ops)
{
    layers_.reserve(kLayers.size());
    for (std::size_t index = 0; index < kLayers.size(); ++index)
    {
        const LayerSpec &spec = kLayers[index];
        layers_.push_back(Layer{
            // The names are string literals, so their data is null-terminated and of static storage.
            .name = spec.name.data(),
            .op = spec.op,
            .index = index,
            .inputWidth = spec.inputWidth,
            .inputHeight = spec.inputHeight,
            .inputSlices = slicesOf(spec.inputChannels),
            .width = spec.width,
            .height = spec.height,
            .outputSlices = slicesOf(spec.outputChannels),
        });
    }
}

// MediaPipe Selfie Segmenter (landscape), written out by hand. Comments name the ONNX nodes of
// onnx-community/mediapipe_selfie_segmentation_landscape that each pass replaces.
void MPLSNetwork::infer()
{
    ops_.beginFrame();

    // MARK: Encoder

    // conv1 + HardSwish; also the 128x72 skip connection.
    const Tensor &stem = run(DenseOp{.layer = layers_[kLayer<"conv1">], .a = ops_.input()});
    const Tensor &expanded1 = run(DenseOp{.layer = layers_[kLayer<"conv2_1">], .a = stem});
    const Tensor &reduced1 = run(DepthwiseOp{.layer = layers_[kLayer<"conv2_2">], .a = expanded1});
    const Tensor &gate1 = run(
        SqueezeExcitationOp{.reduce = layers_[kLayer<"conv3_1">], .expand = layers_[kLayer<"conv3_2">], .a = reduced1});
    // Mul + conv3_3; also the 64x36 skip connection.
    const Tensor &skip64x36 = run(DenseOp{.layer = layers_[kLayer<"conv3_3">], .a = reduced1, .scale = &gate1});

    const Tensor &expanded2 = run(DenseOp{.layer = layers_[kLayer<"conv4_1">], .a = skip64x36});
    const Tensor &reduced2 = run(DepthwiseOp{.layer = layers_[kLayer<"conv4_2">], .a = expanded2});
    const Tensor &projected2 = run(DenseOp{.layer = layers_[kLayer<"conv4_3">], .a = reduced2});

    const Tensor &expanded3 = run(DenseOp{.layer = layers_[kLayer<"conv5_1">], .a = projected2});
    const Tensor &filtered3 = run(DepthwiseOp{.layer = layers_[kLayer<"conv5_2">], .a = expanded3});
    // conv5_3 + Add; also the 32x18 skip connection.
    const Tensor &skip32x18 =
        run(DenseOp{.layer = layers_[kLayer<"conv5_3">], .a = filtered3, .residual = &projected2});

    const Tensor &expanded4 = run(DenseOp{.layer = layers_[kLayer<"conv6_1">], .a = skip32x18});
    const Tensor &reduced4 = run(DepthwiseOp{.layer = layers_[kLayer<"conv6_2">], .a = expanded4});
    const Tensor &gate4 = run(SqueezeExcitationOp{
        .reduce = layers_[kLayer<"sub_block1_conv1">], .expand = layers_[kLayer<"sub_block1_conv2">], .a = reduced4});
    const Tensor *features =
        &run(DenseOp{.layer = layers_[kLayer<"sub_block1_conv3">], .a = reduced4, .scale = &gate4});

    // block1 .. block4: inverted residual blocks with squeeze-and-excitation at 16x9.
    struct ResidualBlock
    {
        const Layer &conv1;
        const Layer &conv2;
        const Layer &reduce;
        const Layer &expand;
        const Layer &conv3;
    };
    const ResidualBlock blocks[] = {
        {layers_[kLayer<"block1_conv1">], layers_[kLayer<"block1_conv2">], layers_[kLayer<"block1_sub_block_conv1">],
         layers_[kLayer<"block1_sub_block_conv2">], layers_[kLayer<"block1_sub_block_conv3">]},
        {layers_[kLayer<"block2_conv1">], layers_[kLayer<"block2_conv2">], layers_[kLayer<"block2_sub_block_conv1">],
         layers_[kLayer<"block2_sub_block_conv2">], layers_[kLayer<"block2_sub_block_conv3">]},
        {layers_[kLayer<"block3_conv1">], layers_[kLayer<"block3_conv2">], layers_[kLayer<"block3_sub_block_conv1">],
         layers_[kLayer<"block3_sub_block_conv2">], layers_[kLayer<"block3_sub_block_conv3">]},
        {layers_[kLayer<"block4_conv1">], layers_[kLayer<"block4_conv2">], layers_[kLayer<"block4_sub_block_conv1">],
         layers_[kLayer<"block4_sub_block_conv2">], layers_[kLayer<"block4_sub_block_conv3">]},
    };
    for (const ResidualBlock &block : blocks)
    {
        const Tensor &expanded = run(DenseOp{.layer = block.conv1, .a = *features});
        const Tensor &filtered = run(DepthwiseOp{.layer = block.conv2, .a = expanded});
        const Tensor &gate = run(SqueezeExcitationOp{.reduce = block.reduce, .expand = block.expand, .a = filtered});
        // Mul + conv3 + Add
        features = &run(DenseOp{.layer = block.conv3, .a = filtered, .scale = &gate, .residual = features});
    }

    // conv7 + Relu, gated by sigmoid(conv8(mean(block4))). The gate is applied when the decoder
    // reads the head, which is exact because resizing commutes with a per-channel scale.
    const Tensor &head = run(DenseOp{.layer = layers_[kLayer<"conv7">], .a = *features});
    const Tensor &headGate = run(GateOp{.expand = layers_[kLayer<"conv8">], .a = *features});

    // MARK: Decoder

    const Tensor &decoded1 = run(DecoderBlockOp{.conv1 = layers_[kLayer<"final_block1_conv1">],
                                                .conv2 = layers_[kLayer<"final_block1_conv2">],
                                                .conv3 = layers_[kLayer<"final_block1_conv3">],
                                                .conv4 = layers_[kLayer<"final_block1_conv4">],
                                                .conv5 = layers_[kLayer<"final_block1_conv5">],
                                                .low = head,
                                                .lowScale = &headGate,
                                                .skip = skip32x18});
    const Tensor &decoded2 = run(DecoderBlockOp{.conv1 = layers_[kLayer<"final_block2_conv1">],
                                                .conv2 = layers_[kLayer<"final_block2_conv2">],
                                                .conv3 = layers_[kLayer<"final_block2_conv3">],
                                                .conv4 = layers_[kLayer<"final_block2_conv4">],
                                                .conv5 = layers_[kLayer<"final_block2_conv5">],
                                                .low = decoded1,
                                                .skip = skip64x36});
    const Tensor &decoded3 = run(DecoderBlockOp{.conv1 = layers_[kLayer<"final_block3_conv1">],
                                                .conv2 = layers_[kLayer<"final_block3_conv2">],
                                                .conv3 = layers_[kLayer<"final_block3_conv3">],
                                                .conv4 = layers_[kLayer<"final_block3_conv4">],
                                                .conv5 = layers_[kLayer<"final_block3_conv5">],
                                                .low = decoded2,
                                                .skip = stem});

    // conv_transpose + Sigmoid into the 256x144 output of the backend.
    run(DeconvOp{.layer = layers_[kLayer<"conv_transpose">], .a = decoded3});
}

auto MPLSNetwork::run(const DecoderBlockOp &op) -> const Tensor &
{
    // interp/Resize + conv1
    const Tensor &projected = run(DenseOp{.layer = op.conv1, .a = op.low, .scale = op.lowScale});
    // Add + ReduceMean + conv2 + Relu + conv3 + Sigmoid
    const Tensor &gate = run(GateOp{.expand = op.conv3, .a = projected, .reduce = &op.conv2, .b = &op.skip});
    // Mul + Add_1 + conv4 + Relu_1
    const Tensor &merged = run(DenseOp{.layer = op.conv4, .a = projected, .b = &op.skip, .scaleB = &gate});
    // conv5 + Relu_2 + Add_2
    return run(DepthwiseOp{.layer = op.conv5, .a = merged});
}

auto MPLSNetwork::run(const SqueezeExcitationOp &op) -> const Tensor &
{
    return run(GateOp{.expand = op.expand, .a = op.a, .reduce = &op.reduce});
}

// MARK: - Checks

// Every input of a dense layer is checked against the layer, so that a wrong tensor cannot be wired in silently.
auto MPLSNetwork::run(const DenseOp &op) -> const Tensor &
{
    const Layer &layer = op.layer;
    requireInput(layer, LayerKind::Dense, op.a);
    const LayerInputs reads = inputsOf(layer.op);
    if (!fitsOptional(op.scale, reads.scale, 1, 1, layer.inputSlices) ||
        !fitsOptional(op.b, reads.b, layer.inputWidth, layer.inputHeight, layer.inputSlices) ||
        !fitsOptional(op.scaleB, reads.b, 1, 1, layer.inputSlices) ||
        !fitsOptional(op.residual, reads.residual, layer.width, layer.height, layer.outputSlices))
    {
        throw MPLSLayerError(MPLSLayerError::Reason::kWiredToOtherInputs, layer.name);
    }
    return ops_.run(op);
}

auto MPLSNetwork::run(const DepthwiseOp &op) -> const Tensor &
{
    requireInput(op.layer, LayerKind::Depthwise, op.a);
    return ops_.run(op);
}

auto MPLSNetwork::run(const GateOp &op) -> const Tensor &
{
    // A layer of the gate reads and writes 1x1 tensors: the means, or the output of reduce.
    const auto fits = [](const Layer &layer, std::uint32_t slices) noexcept {
        return layer.op == LayerOp::Conv1x1 && layer.inputWidth == 1 && layer.inputHeight == 1 &&
               layer.inputSlices == slices && layer.width == 1 && layer.height == 1;
    };
    const Layer &first = op.reduce ? *op.reduce : op.expand;
    if ((op.b && !hasShape(*op.b, op.a.width, op.a.height, op.a.slices)) || !fits(first, op.a.slices))
    {
        throw MPLSLayerError(MPLSLayerError::Reason::kWiredToOtherInputs, first.name);
    }
    if (op.reduce && !fits(op.expand, op.reduce->outputSlices))
    {
        throw MPLSLayerError(MPLSLayerError::Reason::kWiredToOtherInputs, op.expand.name);
    }
    return ops_.run(op);
}

void MPLSNetwork::run(const DeconvOp &op)
{
    requireInput(op.layer, LayerKind::Transposed, op.a);
    ops_.run(op);
}

} // namespace BackgroundRemoval
