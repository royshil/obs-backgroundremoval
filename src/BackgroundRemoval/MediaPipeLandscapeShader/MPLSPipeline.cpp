// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "MPLSPipeline.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <new>
#include <stdexcept>
#include <string>
#include <utility>

#include <graphics/vec4.h>

#include <plugin-support.h>

#include "MPLSEffect.hpp"
#include "MPLSOps.hpp"

// The layers, defined in generated/MPLSPipeline.generated.cpp by
// Models/MediaPipeLandscape/Shader/GenerateWeights.py.
namespace BackgroundRemoval::MPLSDetail::MPLSWeights
{

extern const Layer conv1;
extern const Layer conv2_1;
extern const Layer conv2_2;
extern const Layer conv3_1;
extern const Layer conv3_2;
extern const Layer conv3_3;
extern const Layer conv4_1;
extern const Layer conv4_2;
extern const Layer conv4_3;
extern const Layer conv5_1;
extern const Layer conv5_2;
extern const Layer conv5_3;
extern const Layer conv6_1;
extern const Layer conv6_2;
extern const Layer sub_block1_conv1;
extern const Layer sub_block1_conv2;
extern const Layer sub_block1_conv3;
extern const Layer block1_conv1;
extern const Layer block1_conv2;
extern const Layer block1_sub_block_conv1;
extern const Layer block1_sub_block_conv2;
extern const Layer block1_sub_block_conv3;
extern const Layer block2_conv1;
extern const Layer block2_conv2;
extern const Layer block2_sub_block_conv1;
extern const Layer block2_sub_block_conv2;
extern const Layer block2_sub_block_conv3;
extern const Layer block3_conv1;
extern const Layer block3_conv2;
extern const Layer block3_sub_block_conv1;
extern const Layer block3_sub_block_conv2;
extern const Layer block3_sub_block_conv3;
extern const Layer block4_conv1;
extern const Layer block4_conv2;
extern const Layer block4_sub_block_conv1;
extern const Layer block4_sub_block_conv2;
extern const Layer block4_sub_block_conv3;
extern const Layer conv7;
extern const Layer conv8;
extern const Layer final_block1_conv1;
extern const Layer final_block1_conv2;
extern const Layer final_block1_conv3;
extern const Layer final_block1_conv4;
extern const Layer final_block1_conv5;
extern const Layer final_block2_conv1;
extern const Layer final_block2_conv2;
extern const Layer final_block2_conv3;
extern const Layer final_block2_conv4;
extern const Layer final_block2_conv5;
extern const Layer final_block3_conv1;
extern const Layer final_block3_conv2;
extern const Layer final_block3_conv3;
extern const Layer final_block3_conv4;
extern const Layer final_block3_conv5;
extern const Layer conv_transpose;

extern const std::array<const Layer *, 55> layers;

} // namespace BackgroundRemoval::MPLSDetail::MPLSWeights

namespace BackgroundRemoval::MPLSDetail
{

namespace
{

constexpr auto slicesOf(std::uint32_t channels) noexcept -> std::uint32_t
{
    return (channels + 3) / 4;
}

auto toInt(std::uint32_t value) noexcept -> int
{
    return static_cast<int>(value);
}

/// Saves the render state that the pipeline changes and restores it on destruction. Framebuffer
/// sRGB is turned off meanwhile, so that the passes store values as they compute them, whatever the
/// caller left enabled.
class RenderStateGuard final
{
  public:
    RenderStateGuard() noexcept
        : renderTarget_(gs_get_render_target()), zstencil_(gs_get_zstencil_target()), colorSpace_(gs_get_color_space()),
          framebufferSrgb_(gs_framebuffer_srgb_enabled())
    {
        gs_blend_state_push();
        gs_matrix_push();
        gs_projection_push();
        gs_viewport_push();
        gs_enable_framebuffer_srgb(false);
    }

    ~RenderStateGuard() noexcept
    {
        gs_enable_framebuffer_srgb(framebufferSrgb_);
        gs_viewport_pop();
        gs_projection_pop();
        gs_matrix_pop();
        gs_blend_state_pop();
        gs_set_render_target_with_color_space(renderTarget_, zstencil_, colorSpace_);
    }

    RenderStateGuard(const RenderStateGuard &) = delete;
    auto operator=(const RenderStateGuard &) -> RenderStateGuard & = delete;
    RenderStateGuard(RenderStateGuard &&) = delete;
    auto operator=(RenderStateGuard &&) -> RenderStateGuard & = delete;

  private:
    gs_texture_t *const renderTarget_;
    gs_zstencil_t *const zstencil_;
    const gs_color_space colorSpace_;
    const bool framebufferSrgb_;
};

// gs_effect_loop() draws nothing when a technique is missing, so check the names up front.
void requireTechnique(gs_effect_t *effect, const char *name)
{
    if (!gs_effect_get_technique(effect, name))
    {
        throw MPLSEffectError(MPLSEffectError::Missing::kTechnique, name);
    }
}

} // namespace

} // namespace BackgroundRemoval::MPLSDetail

namespace BackgroundRemoval
{

namespace
{

namespace W = MPLSDetail::MPLSWeights;

using MPLSDetail::RenderStateGuard;
using MPLSDetail::requireTechnique;
using MPLSDetail::slicesOf;
using MPLSDetail::toInt;
using MPLSOps::DecoderBlockOp;
using MPLSOps::DeconvOp;
using MPLSOps::DenseOp;
using MPLSOps::DepthwiseOp;
using MPLSOps::MeanOp;
using MPLSOps::SqueezeExcitationOp;

} // namespace

MPLSPipeline::MPLSPipeline(obs_data_t *settings, obs_source_t *source, std::uint32_t sourceWidth,
                           std::uint32_t sourceHeight)
    : settings_(settings), source_(source), effect_(makeMPLSEffect()), sourceWidth_(sourceWidth),
      sourceHeight_(sourceHeight)
{
    if (!settings_ || !source_ || sourceWidth_ == 0 || sourceHeight_ == 0)
    {
        throw std::invalid_argument("MPLSPipeline requires settings, a source and a frame size");
    }

    // One technique (named after the layer) and one weight and bias texture per layer. Weights are
    // RGBA16F, which holds them exactly; the generated arrays are rows of IEEE half texels without
    // padding, as gs_texture_create() reads them. Shaders read them as floats.
    for (const Layer *layer : W::layers)
    {
        LayerResources resources;
        requireTechnique(effect_.effect, layer->name);
        const auto *weights = reinterpret_cast<const std::uint8_t *>(layer->weights);
        const auto *bias = reinterpret_cast<const std::uint8_t *>(layer->bias);
        resources.weights.reset(
            gs_texture_create(layer->weightsWidth, layer->weightsHeight, GS_RGBA16F, 1, &weights, 0));
        resources.bias.reset(gs_texture_create(layer->biasWidth, 1, GS_RGBA16F, 1, &bias, 0));
        if (!resources.weights || !resources.bias)
        {
            throw MPLSLayerError(MPLSLayerError::Reason::kWeightTexturesNotCreated, layer->name);
        }
        layers_.emplace(layer, std::move(resources));
    }

    modelInput_.texture.reset(gs_texture_create(kModelWidth, kModelHeight, GS_BGRA, 1, nullptr, GS_RENDER_TARGET));
    modelInput_.width = kModelWidth;
    modelInput_.height = kModelHeight;
    modelInput_.slices = 1;
    // MaskCompositor only compares the foreground probability with the threshold, so 8 bits are
    // enough.
    probability_.reset(gs_texture_create(kModelWidth, kModelHeight, GS_R8, 1, nullptr, GS_RENDER_TARGET));
    sourceTexture_.reset(gs_texture_create(sourceWidth_, sourceHeight_, GS_BGRA, 1, nullptr, GS_RENDER_TARGET));
    if (!modelInput_.texture || !probability_ || !sourceTexture_)
    {
        throw std::runtime_error("Failed to create the MediaPipeLandscape textures");
    }

    static_cast<void>(update());
}

MPLSPipeline::~MPLSPipeline() noexcept = default;

auto MPLSPipeline::update() noexcept -> bool
{
    compositor_.setBlurEnabled(obs_data_get_bool(settings_, kBlurBgKey));
    compositor_.setBlurStrength(static_cast<float>(obs_data_get_double(settings_, kBlurBgFactorKey)));
    const double percent = obs_data_get_double(settings_, kBlurBgFocusRatioKey);
    const double ratio = std::isfinite(percent) ? std::clamp(percent, -100.0, 100.0) : -100.0;
    compositor_.setBlurFocusPoint(static_cast<float>(focusPointFromRatio(ratio)));
    return true;
}

// MARK: - Rendering

void MPLSPipeline::videoRender() noexcept
{
    // The filter context recreates the pipeline when the target's size changes; until then, and
    // after a failure, draw nothing rather than the unfiltered background.
    obs_source_t *const target = obs_filter_get_target(source_);
    if (failed_ || !target || obs_source_get_base_width(target) != sourceWidth_ ||
        obs_source_get_base_height(target) != sourceHeight_)
    {
        return;
    }
    const std::uint32_t width = sourceWidth_;
    const std::uint32_t height = sourceHeight_;

    try
    {
        RenderStateGuard guard;
        vec4 zero;
        vec4_zero(&zero);

        gs_matrix_identity();

        // Render the filter target the same way as obs_source_process_filter_begin().
        gs_set_render_target_with_color_space(sourceTexture_.get(), nullptr, GS_CS_SRGB);
        gs_ortho(0.0F, static_cast<float>(width), 0.0F, static_cast<float>(height), -100.0F, 100.0F);
        gs_set_viewport(0, 0, toInt(width), toInt(height));
        gs_clear(GS_CLEAR_COLOR, &zero, 0.0F, 0);
        gs_blend_function_separate(GS_BLEND_SRCALPHA, GS_BLEND_INVSRCALPHA, GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
        obs_source_t *const parent = obs_filter_get_parent(source_);
        const std::uint32_t parentFlags = parent ? obs_source_get_output_flags(parent) : 0;
        if (target == parent && (parentFlags & (OBS_SOURCE_CUSTOM_DRAW | OBS_SOURCE_ASYNC)) == 0)
        {
            obs_source_default_render(target);
        }
        else
        {
            obs_source_video_render(target);
        }

        gs_enable_blending(false);
        drawPass("Draw", modelInput_, PassTextures{.image = sourceTexture_.get()});

        infer();
        compositor_.prepare(sourceTexture_.get(), probability_.get(), width, height);
    }
    catch (const std::bad_alloc &)
    {
        return;
    }
    catch (const MPLSEffectError &error)
    {
        obs_log(LOG_ERROR, "MPLSPipeline failed: %s: %s", error.what(), error.name());
        failed_ = true;
        return;
    }
    catch (const MPLSLayerError &error)
    {
        obs_log(LOG_ERROR, "MPLSPipeline failed: %s: %s", error.what(), error.layerName());
        failed_ = true;
        return;
    }
    catch (const std::exception &exception)
    {
        obs_log(LOG_ERROR, "MPLSPipeline failed: %s", exception.what());
        failed_ = true;
        return;
    }

    compositor_.draw(sourceTexture_.get(), width, height);
}

// MARK: - Network

// MediaPipe Selfie Segmenter (landscape), written out by hand. Comments name the ONNX nodes of
// onnx-community/mediapipe_selfie_segmentation_landscape that each pass replaces.
void MPLSPipeline::infer()
{
    nextTensor_ = 0;

    // MARK: Encoder

    // conv1 + HardSwish; also the 128x72 skip connection.
    const Tensor &stem = run(DenseOp{.layer = W::conv1, .a = modelInput_, .channels = 16, .width = 128, .height = 72});
    const Tensor &expanded1 = run(DenseOp{.layer = W::conv2_1, .a = stem, .channels = 16, .width = 128, .height = 72});
    const Tensor &reduced1 = run(DepthwiseOp{.layer = W::conv2_2, .a = expanded1, .width = 64, .height = 36});
    const Tensor &gate1 =
        run(SqueezeExcitationOp{.reduce = W::conv3_1, .expand = W::conv3_2, .a = reduced1, .hidden = 8});
    // Mul + conv3_3; also the 64x36 skip connection.
    const Tensor &skip64x36 =
        run(DenseOp{.layer = W::conv3_3, .a = reduced1, .channels = 16, .width = 64, .height = 36, .scale = &gate1});

    const Tensor &expanded2 =
        run(DenseOp{.layer = W::conv4_1, .a = skip64x36, .channels = 72, .width = 64, .height = 36});
    const Tensor &reduced2 = run(DepthwiseOp{.layer = W::conv4_2, .a = expanded2, .width = 32, .height = 18});
    const Tensor &projected2 =
        run(DenseOp{.layer = W::conv4_3, .a = reduced2, .channels = 24, .width = 32, .height = 18});

    const Tensor &expanded3 =
        run(DenseOp{.layer = W::conv5_1, .a = projected2, .channels = 88, .width = 32, .height = 18});
    const Tensor &filtered3 = run(DepthwiseOp{.layer = W::conv5_2, .a = expanded3, .width = 32, .height = 18});
    // conv5_3 + Add; also the 32x18 skip connection.
    const Tensor &skip32x18 = run(DenseOp{
        .layer = W::conv5_3, .a = filtered3, .channels = 24, .width = 32, .height = 18, .residual = &projected2});

    const Tensor &expanded4 =
        run(DenseOp{.layer = W::conv6_1, .a = skip32x18, .channels = 96, .width = 32, .height = 18});
    const Tensor &reduced4 = run(DepthwiseOp{.layer = W::conv6_2, .a = expanded4, .width = 16, .height = 9});
    const Tensor &gate4 = run(
        SqueezeExcitationOp{.reduce = W::sub_block1_conv1, .expand = W::sub_block1_conv2, .a = reduced4, .hidden = 24});
    const Tensor *features = &run(DenseOp{
        .layer = W::sub_block1_conv3, .a = reduced4, .channels = 32, .width = 16, .height = 9, .scale = &gate4});

    // block1 .. block4: inverted residual blocks with squeeze-and-excitation at 16x9.
    struct ResidualBlock
    {
        const Layer &conv1;
        const Layer &conv2;
        const Layer &reduce;
        const Layer &expand;
        const Layer &conv3;
        std::uint32_t channels;
        std::uint32_t hidden;
    };
    const ResidualBlock blocks[] = {
        {W::block1_conv1, W::block1_conv2, W::block1_sub_block_conv1, W::block1_sub_block_conv2,
         W::block1_sub_block_conv3, 128, 32},
        {W::block2_conv1, W::block2_conv2, W::block2_sub_block_conv1, W::block2_sub_block_conv2,
         W::block2_sub_block_conv3, 128, 32},
        {W::block3_conv1, W::block3_conv2, W::block3_sub_block_conv1, W::block3_sub_block_conv2,
         W::block3_sub_block_conv3, 96, 24},
        {W::block4_conv1, W::block4_conv2, W::block4_sub_block_conv1, W::block4_sub_block_conv2,
         W::block4_sub_block_conv3, 96, 24},
    };
    for (const ResidualBlock &block : blocks)
    {
        const Tensor &expanded =
            run(DenseOp{.layer = block.conv1, .a = *features, .channels = block.channels, .width = 16, .height = 9});
        const Tensor &filtered = run(DepthwiseOp{.layer = block.conv2, .a = expanded, .width = 16, .height = 9});
        const Tensor &gate = run(
            SqueezeExcitationOp{.reduce = block.reduce, .expand = block.expand, .a = filtered, .hidden = block.hidden});
        // Mul + conv3 + Add
        features = &run(DenseOp{.layer = block.conv3,
                                .a = filtered,
                                .channels = 32,
                                .width = 16,
                                .height = 9,
                                .scale = &gate,
                                .residual = features});
    }

    // conv7 + Relu, gated by sigmoid(conv8(mean(block4))). The gate is applied when the decoder
    // reads the head, which is exact because resizing commutes with a per-channel scale.
    const Tensor &head = run(DenseOp{.layer = W::conv7, .a = *features, .channels = 128, .width = 16, .height = 9});
    const Tensor &headGate =
        run(DenseOp{.layer = W::conv8, .a = run(MeanOp{.a = *features}), .channels = 128, .width = 1, .height = 1});

    // MARK: Decoder

    const Tensor &decoded1 = run(DecoderBlockOp{.conv1 = W::final_block1_conv1,
                                                .conv2 = W::final_block1_conv2,
                                                .conv3 = W::final_block1_conv3,
                                                .conv4 = W::final_block1_conv4,
                                                .conv5 = W::final_block1_conv5,
                                                .low = head,
                                                .lowScale = &headGate,
                                                .skip = skip32x18,
                                                .channels = 24});
    const Tensor &decoded2 = run(DecoderBlockOp{.conv1 = W::final_block2_conv1,
                                                .conv2 = W::final_block2_conv2,
                                                .conv3 = W::final_block2_conv3,
                                                .conv4 = W::final_block2_conv4,
                                                .conv5 = W::final_block2_conv5,
                                                .low = decoded1,
                                                .skip = skip64x36,
                                                .channels = 16});
    const Tensor &decoded3 = run(DecoderBlockOp{.conv1 = W::final_block3_conv1,
                                                .conv2 = W::final_block3_conv2,
                                                .conv3 = W::final_block3_conv3,
                                                .conv4 = W::final_block3_conv4,
                                                .conv5 = W::final_block3_conv5,
                                                .low = decoded2,
                                                .skip = stem,
                                                .channels = 16});

    // conv_transpose + Sigmoid into the 256x144 probability texture.
    run(DeconvOp{.layer = W::conv_transpose, .a = decoded3});
}

auto MPLSPipeline::run(const DecoderBlockOp &op) -> const Tensor &
{
    const std::uint32_t width = op.skip.width;
    const std::uint32_t height = op.skip.height;

    // interp/Resize + conv1
    const Tensor &projected = run(DenseOp{.layer = op.conv1,
                                          .a = op.low,
                                          .channels = op.channels,
                                          .width = width,
                                          .height = height,
                                          .scale = op.lowScale});
    // Add + ReduceMean + conv2 + Relu + conv3 + Sigmoid
    const Tensor &pooled = run(MeanOp{.a = projected, .b = &op.skip});
    const Tensor &hidden =
        run(DenseOp{.layer = op.conv2, .a = pooled, .channels = op.channels, .width = 1, .height = 1});
    const Tensor &gate = run(DenseOp{.layer = op.conv3, .a = hidden, .channels = op.channels, .width = 1, .height = 1});
    // Mul + Add_1 + conv4 + Relu_1
    const Tensor &merged = run(DenseOp{.layer = op.conv4,
                                       .a = projected,
                                       .channels = op.channels,
                                       .width = width,
                                       .height = height,
                                       .b = &op.skip,
                                       .scaleB = &gate});
    // conv5 + Relu_2 + Add_2
    return run(DepthwiseOp{.layer = op.conv5, .a = merged, .width = width, .height = height});
}

auto MPLSPipeline::run(const SqueezeExcitationOp &op) -> const Tensor &
{
    const Tensor &pooled = run(MeanOp{.a = op.a});
    const Tensor &squeezed =
        run(DenseOp{.layer = op.reduce, .a = pooled, .channels = op.hidden, .width = 1, .height = 1});
    return run(DenseOp{.layer = op.expand, .a = squeezed, .channels = op.a.slices * 4, .width = 1, .height = 1});
}

// MARK: - Passes

auto MPLSPipeline::allocate(std::uint32_t width, std::uint32_t height, std::uint32_t slices) -> const Tensor &
{
    if (nextTensor_ == tensors_.size())
    {
        Tensor tensor;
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

    const Tensor &tensor = tensors_[nextTensor_++];
    if (tensor.width != width || tensor.height != height || tensor.slices != slices)
    {
        throw std::logic_error("MediaPipeLandscape tensor allocation sequence changed");
    }
    return tensor;
}

auto MPLSPipeline::technique(const std::string &name) -> const char *
{
    auto [it, inserted] = techniques_.insert(name);
    if (inserted)
    {
        requireTechnique(effect_.effect, it->c_str());
    }
    return it->c_str();
}

auto MPLSPipeline::resources(const Layer &layer) const -> const LayerResources &
{
    const auto it = layers_.find(&layer);
    if (it == layers_.end())
    {
        throw MPLSLayerError(MPLSLayerError::Reason::kNoResources, layer.name);
    }
    return it->second;
}

// Draws a pass. Every texture parameter is set in the loop body, right before the draw it is for;
// the end of the loop clears them all.
void MPLSPipeline::draw(const char *technique, gs_texture_t *target, std::uint32_t width, std::uint32_t height,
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
        gs_effect_set_texture(effect_.epImage, textures.image);
        gs_draw_sprite(nullptr, 0, width, height);
    }
}

void MPLSPipeline::drawPass(const char *technique, const Tensor &output, const PassTextures &textures) noexcept
{
    draw(technique, output.texture.get(), output.width * output.slices, output.height, textures);
}

// The textures of a layer's pass on input A: A, and the layer's weights and bias.
auto MPLSPipeline::layerTextures(const Layer &layer, const Tensor &a) const -> PassTextures
{
    const LayerResources &layerResources = resources(layer);
    return PassTextures{
        .tensor = a.texture.get(),
        .weights = layerResources.weights.get(),
        .bias = layerResources.bias.get(),
    };
}

// Draws a dense layer. Its technique fixes all shapes; the weight texture shape is checked against
// A and the output so that a wrong layer cannot be wired in silently.
auto MPLSPipeline::run(const DenseOp &op) -> const Tensor &
{
    const std::uint32_t slices = slicesOf(op.channels);
    if (op.layer.weightsHeight != slices || op.layer.weightsWidth % (op.a.slices * 4) != 0)
    {
        throw MPLSLayerError(MPLSLayerError::Reason::kShapeMismatch, op.layer.name);
    }
    PassTextures textures = layerTextures(op.layer, op.a);
    textures.scale = op.scale ? op.scale->texture.get() : nullptr;
    textures.tensorB = op.b ? op.b->texture.get() : nullptr;
    textures.scaleB = op.scaleB ? op.scaleB->texture.get() : nullptr;
    textures.tensorR = op.residual ? op.residual->texture.get() : nullptr;
    const Tensor &output = allocate(op.width, op.height, slices);
    drawPass(op.layer.name, output, textures);
    return output;
}

auto MPLSPipeline::run(const DepthwiseOp &op) -> const Tensor &
{
    if (op.layer.weightsHeight != op.a.slices)
    {
        throw MPLSLayerError(MPLSLayerError::Reason::kShapeMismatch, op.layer.name);
    }
    const Tensor &output = allocate(op.width, op.height, op.a.slices);
    drawPass(op.layer.name, output, layerTextures(op.layer, op.a));
    return output;
}

// Per-column sums, then per-slice means. The techniques are named after the shape of A.
auto MPLSPipeline::run(const MeanOp &op) -> const Tensor &
{
    const Tensor &a = op.a;
    const Tensor *const b = op.b;

    // FIXME: Wire the techniques statically. The names are built from the shape until then (SP-00021).
    // Dynamic string: temporary, until the FIXME above is resolved.
    const std::string shape = std::to_string(a.width) + "x" + std::to_string(a.height) + "x" + std::to_string(a.slices);

    const Tensor &columns = allocate(a.width * a.slices, 1, 1);
    drawPass(technique((b ? "ColumnSumAddB_" : "ColumnSum_") + shape), columns,
             PassTextures{.tensor = a.texture.get(), .tensorB = b ? b->texture.get() : nullptr});

    const Tensor &output = allocate(1, 1, a.slices);
    drawPass(technique("RowMean_" + shape), output, PassTextures{.tensor = columns.texture.get()});
    return output;
}

void MPLSPipeline::run(const DeconvOp &op)
{
    draw(op.layer.name, probability_.get(), kModelWidth, kModelHeight, layerTextures(op.layer, op.a));
}

} // namespace BackgroundRemoval
