// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <cstdint>
#include <exception>

/// The operators of the layers, which MPLSOps::Layer carries. Apart from MPLSLayers.hpp, which defines the X-macros of
/// the network and is included only by the .cpp files that expand them, so that the headers of the network and its
/// backends do not carry those macros to their includers.
namespace BackgroundRemoval::MPLSDetail::MPLSLayers
{

/// The operator of a layer: the computation its pass does, which fixes the tensors the pass reads besides A, the
/// weights and the bias. In MPLSOpsEffect.cpp, the HLSL function its pixel shader calls.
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

/// The tensors a pass of the operator reads besides A, the weights and the bias.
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

namespace BackgroundRemoval
{

/// The weights of a layer of the network cannot be stored by the backend, or the network wires a layer to tensors
/// other than those it is defined for, or reads a ReduceMean of a shape that the backend has no pass for, which only a
/// broken build causes. The message is fixed and the name of the layer, of static storage, is kept apart (SP-00021).
/// Weights that do not fit their layer, and layers whose shapes do not fit their operators, do not compile
/// (MPLSLayers.hpp).
class MPLSLayerError final : public std::exception
{
  public:
    enum class Reason
    {
        kWeightTexturesNotCreated,
        kWiredToOtherInputs,
        kNoMeanPassOfShape,
    };

    MPLSLayerError(const Reason reason, const char *const layerName) noexcept : reason_{reason}, layerName_{layerName}
    {
    }

    [[nodiscard]] auto what() const noexcept -> const char * override
    {
        switch (reason_)
        {
        case Reason::kWeightTexturesNotCreated:
            return "Failed to create the weight textures of a MediaPipeLandscape layer";
        case Reason::kWiredToOtherInputs:
            return "A MediaPipeLandscape layer is wired to inputs other than those it is defined for";
        case Reason::kNoMeanPassOfShape:
            return "A MediaPipeLandscape layer reads a ReduceMean of a shape that has no pass";
        }
        return "MediaPipeLandscape layer error";
    }

    [[nodiscard]] auto reason() const noexcept -> Reason
    {
        return reason_;
    }

    [[nodiscard]] auto layerName() const noexcept -> const char *
    {
        return layerName_;
    }

  private:
    Reason reason_;
    const char *layerName_;
};

/// A backend that evaluates the passes of MediaPipe Selfie Segmenter (landscape) for MPLSNetwork, which wires them.
///
/// The network checks every tensor it gives a pass against the layer of the pass, so a backend receives only the
/// tensors it returned itself, of the shapes the layer reads, and exactly the optional ones the layer's operator reads.
/// It holds the weights of every layer of MPLS_LAYERS, indexed as kLayers in MPLSLayers.hpp, the input of the network
/// and its output, the foreground probability, both kModelWidth x kModelHeight. It uses no API of OBS but the one its
/// passes run on.
class MPLSOps
{
  public:
    static constexpr std::uint32_t kModelWidth = 256;
    static constexpr std::uint32_t kModelHeight = 144;

    /// A packed tensor of width x height, with four channels per slice. A backend keeps its storage in a type derived
    /// from it.
    struct Tensor
    {
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        std::uint32_t slices = 0;

      protected:
        Tensor() = default;
        ~Tensor() = default;
        Tensor(const Tensor &) = default;
        auto operator=(const Tensor &) -> Tensor & = default;
        Tensor(Tensor &&) = default;
        auto operator=(Tensor &&) -> Tensor & = default;
    };

    /// One layer of the network, as MPLS_LAYERS lists it: its name, its operator and its shapes, which the network
    /// checks every tensor it is wired to against, and its index in kLayers, by which the backend finds its weights.
    struct Layer final
    {
        /// The name of the layer, of static storage. In MPLSOpsEffect, also the name of the technique of its pass.
        const char *name;
        MPLSDetail::MPLSLayers::LayerOp op;
        std::size_t index;
        /// The shape of A, which the layer reads.
        std::uint32_t inputWidth;
        std::uint32_t inputHeight;
        std::uint32_t inputSlices;
        /// The shape of the tensor the layer writes.
        std::uint32_t width;
        std::uint32_t height;
        std::uint32_t outputSlices;
    };

    /// A dense layer on A into a tensor of the layer's shape. The layer's operator fixes which of the optional inputs
    /// it reads.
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

    /// The channel gate of squeeze-and-excitation on A, or on A + B of the shape of A: ReduceMean into a 1x1 tensor
    /// with the slices of A, then the 1x1 layer reduce if there is one, then the 1x1 layer expand, into a 1x1 tensor
    /// with the slices of expand. The backend chooses the passes it draws the gate in.
    struct GateOp
    {
        const Layer &expand;
        const Tensor &a;
        const Layer *reduce = nullptr;
        const Tensor *b = nullptr;
    };

    /// conv_transpose + Sigmoid on A into the output of the network.
    struct DeconvOp
    {
        const Layer &layer;
        const Tensor &a;
    };

    MPLSOps() = default;
    virtual ~MPLSOps() noexcept = default;

    MPLSOps(const MPLSOps &) = delete;
    auto operator=(const MPLSOps &) -> MPLSOps & = delete;
    MPLSOps(MPLSOps &&) = delete;
    auto operator=(MPLSOps &&) -> MPLSOps & = delete;

    /// The input of the network, kModelWidth x kModelHeight with one slice, which the backend fills before the network
    /// is evaluated.
    [[nodiscard]] virtual auto input() const noexcept -> const Tensor & = 0;

    /// Starts the evaluation of a frame. The tensors returned since the last call may be reused from here on.
    virtual void beginFrame() noexcept = 0;

    // Evaluates an operator, and returns its output, a tensor of the backend valid until the next beginFrame().
    virtual auto run(const DenseOp &op) -> const Tensor & = 0;
    virtual auto run(const DepthwiseOp &op) -> const Tensor & = 0;
    virtual auto run(const GateOp &op) -> const Tensor & = 0;
    /// Writes the output of the network.
    virtual void run(const DeconvOp &op) = 0;
};

} // namespace BackgroundRemoval
