// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "MPLSPipeline.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <new>
#include <stdexcept>
#include <utility>

#include <graphics/vec4.h>

#include <plugin-support.h>

#include "MPLSEffect.hpp"
#include "MPLSLayers.hpp"
#include "MPLSOps.hpp"

namespace BackgroundRemoval::MPLSDetail
{

namespace
{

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
/// the techniques of its column sums and of its row means in MPLSEffect.cpp.
struct MeanSpec
{
    const char *columnSum;
    const char *rowMean;
    std::uint32_t width;
    std::uint32_t height;
    std::uint32_t slices;
    bool addsB;
};

#define MPLS_MEAN_SPEC(kind, width, height, slices)                                                                    \
    MeanSpec{MPLS_MEAN_TECHNIQUE(kind, width, height, slices, ColumnSum),                                              \
             MPLS_MEAN_TECHNIQUE(kind, width, height, slices, RowMean),                                                \
             width,                                                                                                    \
             height,                                                                                                   \
             slices,                                                                                                   \
             MPLSLayers::MeanKind::kind == MPLSLayers::MeanKind::MeanAddB},

/// The ReduceMean passes, as MPLS_MEANS lists them.
constexpr MeanSpec kMeans[] = {MPLS_MEANS(MPLS_MEAN_SPEC)};

#undef MPLS_MEAN_SPEC

auto hasShape(const MPLSOps::Tensor &tensor, std::uint32_t width, std::uint32_t height, std::uint32_t slices) noexcept
    -> bool
{
    return tensor.width == width && tensor.height == height && tensor.slices == slices;
}

/// Whether an optional input is given exactly when the layer reads it, and then of the shape it reads.
auto fitsOptional(const MPLSOps::Tensor *tensor, bool reads, std::uint32_t width, std::uint32_t height,
                  std::uint32_t slices) noexcept -> bool
{
    return reads ? tensor && hasShape(*tensor, width, height, slices) : !tensor;
}

/// Throws unless A is of the shape that the layer reads, and the layer has weights of the kind.
void requireInput(const MPLSOps::Layer &layer, MPLSLayers::LayerKind kind, const MPLSOps::Tensor &a)
{
    if (MPLSLayers::kindOf(layer.op) != kind || !hasShape(a, layer.inputWidth, layer.inputHeight, layer.inputSlices))
    {
        throw MPLSLayerError(MPLSLayerError::Reason::kWiredToOtherInputs, layer.name);
    }
}

} // namespace

} // namespace BackgroundRemoval::MPLSDetail

namespace BackgroundRemoval
{

namespace
{

using MPLSDetail::fitsOptional;
using MPLSDetail::hasShape;
using MPLSDetail::kMeans;
using MPLSDetail::MeanSpec;
using MPLSDetail::RenderStateGuard;
using MPLSDetail::requireInput;
using MPLSDetail::requireTechnique;
using MPLSDetail::toInt;
using MPLSDetail::MPLSLayers::inputsOf;
using MPLSDetail::MPLSLayers::kLayers;
using MPLSDetail::MPLSLayers::kLayerWeights;
using MPLSDetail::MPLSLayers::LayerInputs;
using MPLSDetail::MPLSLayers::LayerKind;
using MPLSDetail::MPLSLayers::LayerSpec;
using MPLSDetail::MPLSLayers::LayerTextureShape;
using MPLSDetail::MPLSLayers::LayerWeights;
using MPLSDetail::MPLSLayers::slicesOf;
using MPLSDetail::MPLSLayers::textureShapeOf;
using MPLSOps::DecoderBlockOp;
using MPLSOps::DeconvOp;
using MPLSOps::DenseOp;
using MPLSOps::DepthwiseOp;
using MPLSOps::MeanOp;
using MPLSOps::SqueezeExcitationOp;

/// The index of the layer of the name in kLayers and in MPLSPipeline::layers_, as in
/// layers_[kLayer<"conv1">]. A name that is not in kLayers does not compile.
template <MPLSDetail::MPLSLayers::LayerName Name>
constexpr std::size_t kLayer = MPLSDetail::MPLSLayers::layerIndex(Name.view());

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

    meanPasses_.reserve(std::size(kMeans));
    for (const MeanSpec &spec : kMeans)
    {
        meanPasses_.push_back(MeanPass{
            .columnSum = requireTechnique(effect_.effect, spec.columnSum),
            .rowMean = requireTechnique(effect_.effect, spec.rowMean),
            .width = spec.width,
            .height = spec.height,
            .slices = spec.slices,
            .addsB = spec.addsB,
        });
    }

    // One technique (named after the layer) and one weight and bias texture per layer. Weights are
    // RGBA16F, which holds them exactly; the generated arrays are rows of IEEE half texels without
    // padding, as gs_texture_create() reads them. Shaders read them as floats.
    layerTextures_.reserve(kLayers.size() * 2);
    layers_.reserve(kLayers.size());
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
        gs_texture_t *const weights = layerTextures_
                                          .emplace_back(gs_texture_create(shape.weightsWidth, shape.weightsHeight,
                                                                          GS_RGBA16F, 1, &weightsData, 0))
                                          .get();
        gs_texture_t *const bias =
            layerTextures_.emplace_back(gs_texture_create(shape.biasWidth, 1, GS_RGBA16F, 1, &biasData, 0)).get();
        if (!weights || !bias)
        {
            throw MPLSLayerError(MPLSLayerError::Reason::kWeightTexturesNotCreated, name);
        }
        const LayerSpec &spec = kLayers[index];
        layers_.push_back(Layer{
            .name = name,
            .op = spec.op,
            .weights = weights,
            .bias = bias,
            .inputWidth = spec.inputWidth,
            .inputHeight = spec.inputHeight,
            .inputSlices = slicesOf(spec.inputChannels),
            .width = spec.width,
            .height = spec.height,
            .outputSlices = slicesOf(spec.outputChannels),
        });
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
    // An int setting, a percentage (SP-00011).
    const long long percent = obs_data_get_int(settings_, kBlurBgFocusRatioKey);
    const auto ratio = static_cast<double>(std::clamp(percent, -100LL, 100LL));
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
        ++inferredFrames_;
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
    const Tensor &stem = run(DenseOp{.layer = layers_[kLayer<"conv1">], .a = modelInput_});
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
    const Tensor &headGate = run(DenseOp{.layer = layers_[kLayer<"conv8">],
                                         .a = run(MeanOp{.reader = layers_[kLayer<"conv8">], .a = *features})});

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

    // conv_transpose + Sigmoid into the 256x144 probability texture.
    run(DeconvOp{.layer = layers_[kLayer<"conv_transpose">], .a = decoded3});
}

auto MPLSPipeline::run(const DecoderBlockOp &op) -> const Tensor &
{
    // interp/Resize + conv1
    const Tensor &projected = run(DenseOp{.layer = op.conv1, .a = op.low, .scale = op.lowScale});
    // Add + ReduceMean + conv2 + Relu + conv3 + Sigmoid
    const Tensor &pooled = run(MeanOp{.reader = op.conv2, .a = projected, .b = &op.skip});
    const Tensor &hidden = run(DenseOp{.layer = op.conv2, .a = pooled});
    const Tensor &gate = run(DenseOp{.layer = op.conv3, .a = hidden});
    // Mul + Add_1 + conv4 + Relu_1
    const Tensor &merged = run(DenseOp{.layer = op.conv4, .a = projected, .b = &op.skip, .scaleB = &gate});
    // conv5 + Relu_2 + Add_2
    return run(DepthwiseOp{.layer = op.conv5, .a = merged});
}

auto MPLSPipeline::run(const SqueezeExcitationOp &op) -> const Tensor &
{
    const Tensor &pooled = run(MeanOp{.reader = op.reduce, .a = op.a});
    const Tensor &squeezed = run(DenseOp{.layer = op.reduce, .a = pooled});
    return run(DenseOp{.layer = op.expand, .a = squeezed});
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

auto MPLSPipeline::meanPass(const Layer &reader, const Tensor &a, bool addsB) const -> const MeanPass &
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

// Draws a dense layer. Its technique fixes all shapes; every input is checked against the layer so
// that a wrong tensor cannot be wired in silently.
auto MPLSPipeline::run(const DenseOp &op) -> const Tensor &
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
    const Tensor &output = allocate(op.layer.width, op.layer.height, op.layer.outputSlices);
    drawPass(op.layer.name, output,
             PassTextures{
                 .tensor = op.a.texture.get(),
                 .scale = op.scale ? op.scale->texture.get() : nullptr,
                 .tensorB = op.b ? op.b->texture.get() : nullptr,
                 .scaleB = op.scaleB ? op.scaleB->texture.get() : nullptr,
                 .tensorR = op.residual ? op.residual->texture.get() : nullptr,
                 .weights = op.layer.weights,
                 .bias = op.layer.bias,
             });
    return output;
}

auto MPLSPipeline::run(const DepthwiseOp &op) -> const Tensor &
{
    requireInput(op.layer, LayerKind::Depthwise, op.a);
    const Tensor &output = allocate(op.layer.width, op.layer.height, op.layer.outputSlices);
    drawPass(op.layer.name, output,
             PassTextures{.tensor = op.a.texture.get(), .weights = op.layer.weights, .bias = op.layer.bias});
    return output;
}

// Per-column sums, then per-slice means, by the techniques for the shape of A (kMeans).
auto MPLSPipeline::run(const MeanOp &op) -> const Tensor &
{
    const Tensor &a = op.a;
    const Tensor *const b = op.b;
    if (b && !hasShape(*b, a.width, a.height, a.slices))
    {
        throw MPLSLayerError(MPLSLayerError::Reason::kWiredToOtherInputs, op.reader.name);
    }
    const MeanPass &pass = meanPass(op.reader, a, b != nullptr);

    const Tensor &columns = allocate(a.width * a.slices, 1, 1);
    drawPass(pass.columnSum, columns,
             PassTextures{.tensor = a.texture.get(), .tensorB = b ? b->texture.get() : nullptr});

    const Tensor &output = allocate(1, 1, a.slices);
    drawPass(pass.rowMean, output, PassTextures{.tensor = columns.texture.get()});
    return output;
}

// The probability texture is of the model's size, which the last layer writes.
static_assert(kLayers[kLayer<"conv_transpose">].width == MPLSPipeline::kModelWidth &&
              kLayers[kLayer<"conv_transpose">].height == MPLSPipeline::kModelHeight);

void MPLSPipeline::run(const DeconvOp &op)
{
    requireInput(op.layer, LayerKind::Transposed, op.a);
    draw(op.layer.name, probability_.get(), op.layer.width, op.layer.height,
         PassTextures{.tensor = op.a.texture.get(), .weights = op.layer.weights, .bias = op.layer.bias});
}

} // namespace BackgroundRemoval
