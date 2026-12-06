// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <vector>

#include "MPLSOps.hpp"

namespace BackgroundRemoval
{

/// MediaPipe Selfie Segmenter (landscape, 256x144), wired pass by pass on a backend (MPLSOps).
///
/// The network uses no API of OBS, so that it runs the same on every backend: it decides which passes run, in which
/// order and on which tensors, and checks every tensor it wires to a layer against the shapes the layer is defined
/// for, while the backend evaluates the passes.
class MPLSNetwork final
{
  public:
    /// Wires the layers of MPLS_LAYERS to ops, which it borrows and which outlives it.
    explicit MPLSNetwork(MPLSOps &ops);

    /// Evaluates the network on the input of the backend into its output.
    /// @throws MPLSLayerError when a layer is wired to tensors other than those it is defined for, and whatever the
    /// backend throws.
    void infer();

  private:
    using Tensor = MPLSOps::Tensor;
    using Layer = MPLSOps::Layer;

    /// ReduceMean + reduce + Relu + expand + Sigmoid: the per-channel gate of a squeeze-and-excitation block on A, a
    /// 1x1 tensor with the slices of A.
    struct SqueezeExcitationOp
    {
        const Layer &reduce;
        const Layer &expand;
        const Tensor &a;
    };

    /// final_blockN: resizes low 2x to the size of skip, projects it with conv1, merges skip through a channel gate,
    /// then refines the result with a residual depthwise layer.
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

    // Checks an operator against its layer, has the backend evaluate it, and returns its output, a tensor of the
    // backend valid until the next frame.
    auto run(const MPLSOps::DenseOp &op) -> const Tensor &;
    auto run(const MPLSOps::DepthwiseOp &op) -> const Tensor &;
    auto run(const MPLSOps::GateOp &op) -> const Tensor &;
    void run(const MPLSOps::DeconvOp &op);
    auto run(const SqueezeExcitationOp &op) -> const Tensor &;
    auto run(const DecoderBlockOp &op) -> const Tensor &;

    MPLSOps &ops_;
    /// The layers indexed as MPLSLayers::kLayers (MPLSNetwork.cpp).
    std::vector<Layer> layers_;
};

} // namespace BackgroundRemoval
