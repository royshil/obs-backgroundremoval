// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "MPLSOpsEffect.hpp"

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

#include <graphics/vec2.h>
#include <graphics/vec4.h>
#include <util/bmem.h>

#include "MPLSCodeHLSL.hpp"
#include "MPLSCompositorCodeHLSL.hpp"
#include "MPLSLayers.hpp"

// A pass: the pixel shader PS_<name> with the given body, and the technique <name> that draws with it. The name is a
// string literal. MPLS_HLSL_PASSES() (MPLSCodeHLSL.hpp) expands to one per pass of the network.
#define MPLS_HLSL_PASS(name, body)                                                                                     \
    "\nfloat4 PS_" name "(VertData v_in) : TARGET\n{\n" body "}\n"                                                     \
    "technique " name " { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_" name "(v_in); } }\n"

// A pass whose pixel shader returns the expression, written in HLSL as is.
#define MPLS_SIMPLE(name, ...) MPLS_HLSL_PASS(#name, "\treturn " #__VA_ARGS__ ";\n")

namespace BackgroundRemoval
{

namespace
{

// The effect source is kDeclarations, the HLSL functions of MPLSCodeHLSL::kFunctions, then kPasses: a pixel shader and
// a technique per pass of MediaPipe Selfie Segmenter (landscape), and then the pixel shaders of the compositor,
// MPLSCompositorCodeHLSL::kPixelShaders, and kCompositorTechniques. The passes of the layers come from MPLS_LAYERS
// (MPLSLayers.hpp), named after the ONNX initializers (conv2_1 for conv2_1.weight).

// The uniforms, the sampler and the vertex shader.
// clang-format off
constexpr char kDeclarations[] = R"EFFECT(
/*
 * Terms
 *
 * Probability
 *   The foreground probability in [0, 1] in the red channel, of maskWidth x maskHeight texels.
 * Mask
 *   The refined probability, sampled bilinearly at the uv of the fragment: the share of the
 *   foreground in the 5x5 window around each texel, of the size of the probability, or the output
 *   of the guided filter, of the size of the frame.
 * Foreground
 *   Where the mask is at least the mask threshold. The test is binary, so scaling all four
 *   channels by it is correct for both premultiplied and straight alpha.
 * Guide
 *   An image of the guided filter in 32-bit floats, read texel by texel, of maskWidth x maskHeight
 *   texels, or its coefficients in 16-bit floats, sampled bilinearly.
 * Background
 *   The background image, of any size, premultiplied, sampled through backgroundRegion so that it
 *   covers the frame.
 * Level k
 *   Level k of the blur pyramid: level 0 is the frame, and each level is half the size of the one
 *   above it, rounded up.
 */

uniform float4x4 ViewProj;

uniform texture2d tensor;
uniform texture2d scale;

uniform texture2d tensorB;
uniform texture2d scaleB;

uniform texture2d tensorR;
uniform texture2d weights;
uniform texture2d bias;
uniform texture2d weightsE;
uniform texture2d biasE;
uniform texture2d image;

uniform texture2d blurred;
uniform texture2d mask;
uniform texture2d probability;
uniform texture2d guide;
uniform texture2d background;

uniform float threshold;
uniform int maskWidth;
uniform int maskHeight;
uniform float2 halfPixel;
uniform float strength;
uniform float focusPoint;
uniform float levelOffset;
uniform float levelScale;
uniform float eps;
uniform float boxRadius;
uniform float4 backgroundRegion;

sampler_state linearSampler {
	Filter = Linear;
	AddressU = Clamp;
	AddressV = Clamp;
};

struct VertData {
	float4 pos : POSITION;
	float2 uv : TEXCOORD0;
};

VertData VSDefault(VertData v_in)
{
	VertData vert_out;
	vert_out.pos = mul(float4(v_in.pos.xyz, 1.0), ViewProj);
	vert_out.uv = v_in.uv;
	return vert_out;
}

)EFFECT";
// clang-format on

// The passes of the network, then drawImage() and the technique Draw that draws with it. The preprocessor joins it all
// into one string literal.
// clang-format off
constexpr char kPasses[] =
	// MARK: Network
	MPLS_HLSL_PASSES()

	// MARK: Drawing
	R"EFFECT(
/*
 * The source image, resampled to the render target; used to shrink it to the model input.
 * Uniforms: image.
 */
float4 drawImage(VertData v_in)
{
	return image.Sample(linearSampler, v_in.uv);
}
)EFFECT"
	MPLS_SIMPLE(Draw, drawImage(v_in));
// clang-format on

// clang-format off
/// The techniques of the compositor, after MPLSCompositorCodeHLSL::kPixelShaders.
constexpr char kCompositorTechniques[] = R"EFFECT(
technique RefineMask { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_RefineMask(v_in); } }
technique CopyMask { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_CopyMask(v_in); } }
technique Guide { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_Guide(v_in); } }
technique BoxFilterHorizontal { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_BoxFilterHorizontal(v_in); } }
technique BoxFilterVertical { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_BoxFilterVertical(v_in); } }
technique GuidedCoefficients { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_GuidedCoefficients(v_in); } }
technique GuidedFinalize { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_GuidedFinalize(v_in); } }
technique ReplaceBackground { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_ReplaceBackground(v_in); } }
technique RemoveBackground { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_RemoveBackground(v_in); } }
technique Downsample { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_Downsample(v_in); } }
technique Upsample { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_Upsample(v_in); } }
technique DrawFrame { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_DrawFrame(v_in); } }
technique DrawBlurred { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_DrawBlurred(v_in); } }
)EFFECT";
// clang-format on

/// The techniques of the compositor, checked once.
constexpr const char *kCompositorTechniqueNames[] = {"RefineMask",          "CopyMask",          "Guide",
                                                     "BoxFilterHorizontal", "BoxFilterVertical", "GuidedCoefficients",
                                                     "GuidedFinalize",      "ReplaceBackground", "RemoveBackground",
                                                     "Downsample",          "Upsample",          "DrawFrame",
                                                     "DrawBlurred"};

// Dynamic string: joins the shared shader fragments once for libobs to compile as a single effect.
auto makeEffectCode() -> std::string
{
    std::string code(kDeclarations);
    code += MPLSDetail::MPLSCodeHLSL::kFunctions;
    code += kPasses;
    code += MPLSCompositorCodeHLSL::kPixelShaders;
    code += kCompositorTechniques;
    return code;
}

auto requireParam(gs_effect_t *effect, const char *name) -> gs_eparam_t *
{
    gs_eparam_t *const param = gs_effect_get_param_by_name(effect, name);
    if (!param)
    {
        throw MPLSEffectError(MPLSEffectError::Reason::kParameter, name);
    }
    return param;
}

} // namespace

MPLSEffect::MPLSEffect(gs_effect_t *effect)
    : effect(effect), epTensor(requireParam(effect, "tensor")), epScale(requireParam(effect, "scale")),
      epTensorB(requireParam(effect, "tensorB")), epScaleB(requireParam(effect, "scaleB")),
      epTensorR(requireParam(effect, "tensorR")), epWeights(requireParam(effect, "weights")),
      epBias(requireParam(effect, "bias")), epWeightsE(requireParam(effect, "weightsE")),
      epBiasE(requireParam(effect, "biasE")), epImage(requireParam(effect, "image")),
      epBlurred(requireParam(effect, "blurred")), epMask(requireParam(effect, "mask")),
      epProbability(requireParam(effect, "probability")), epThreshold(requireParam(effect, "threshold")),
      epMaskWidth(requireParam(effect, "maskWidth")), epMaskHeight(requireParam(effect, "maskHeight")),
      epHalfPixel(requireParam(effect, "halfPixel")), epStrength(requireParam(effect, "strength")),
      epFocusPoint(requireParam(effect, "focusPoint")), epLevelOffset(requireParam(effect, "levelOffset")),
      epLevelScale(requireParam(effect, "levelScale")), epGuide(requireParam(effect, "guide")),
      epEps(requireParam(effect, "eps")), epBoxRadius(requireParam(effect, "boxRadius")),
      epBackground(requireParam(effect, "background")), epBackgroundRegion(requireParam(effect, "backgroundRegion"))
{
    // gs_effect_loop() draws nothing when a technique is missing. The per-layer techniques are
    // checked by MPLSOpsEffect.
    if (!gs_effect_get_technique(effect, "Draw"))
    {
        throw MPLSEffectError(MPLSEffectError::Reason::kTechnique, "Draw");
    }
    for (const char *technique : kCompositorTechniqueNames)
    {
        if (!gs_effect_get_technique(effect, technique))
        {
            throw MPLSEffectError(MPLSEffectError::Reason::kTechnique, technique);
        }
    }
}

const MPLSEffect &makeMPLSEffect()
{
    static char *s_pErrorString = nullptr;
    static const std::string s_code = makeEffectCode();
    static gs_effect_t *s_effect = gs_effect_create(s_code.c_str(), "kMPLSEffectCode", &s_pErrorString);
    static std::unique_ptr<char, void (*)(void *)> s_errorString(s_pErrorString, &bfree);
    if (!s_effect)
    {
        throw MPLSEffectError(MPLSEffectError::Reason::kCompilation,
                              s_errorString ? s_errorString.get() : "No compiler diagnostic");
    }
    static const MPLSEffect s_mplsEffect(s_effect);
    return s_mplsEffect;
}

// MARK: - MPLSOpsEffect

namespace
{

using MPLSDetail::MPLSLayers::kGateMlps;
using MPLSDetail::MPLSLayers::kLayers;
using MPLSDetail::MPLSLayers::kLayerWeights;
using MPLSDetail::MPLSLayers::LayerTextureShape;
using MPLSDetail::MPLSLayers::LayerWeights;
using MPLSDetail::MPLSLayers::textureShapeOf;

auto toInt(std::uint32_t value) noexcept -> int
{
    return static_cast<int>(value);
}

// gs_effect_loop() draws nothing when a technique is missing, so check the names up front, and
// return the name.
auto requireTechnique(gs_effect_t *effect, const char *name) -> const char *
{
    if (!gs_effect_get_technique(effect, name))
    {
        throw MPLSEffectError(MPLSEffectError::Reason::kTechnique, name);
    }
    return name;
}

/// A ReduceMean pass of the network, over A of width x height x slices, or over A + B: the names of
/// the techniques of its steps, the mean of each slice for one drawn in one pass, or its column sums
/// and its row means for one drawn in two.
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

#define MPLS_MEAN_SPEC_OnePass(kind, width, height, slices)                                                            \
    MPLS_MEAN_TECHNIQUE(kind, width, height, slices, Mean), nullptr, nullptr
#define MPLS_MEAN_SPEC_TwoPasses(kind, width, height, slices)                                                          \
    nullptr, MPLS_MEAN_TECHNIQUE(kind, width, height, slices, ColumnSum),                                              \
        MPLS_MEAN_TECHNIQUE(kind, width, height, slices, RowMean)
#define MPLS_MEAN_SPEC(kind, width, height, slices, passes)                                                            \
    MeanSpec{MPLS_MEAN_SPEC_##passes(kind, width, height, slices), width, height, slices,                              \
             MPLSDetail::MPLSLayers::MeanKind::kind == MPLSDetail::MPLSLayers::MeanKind::MeanAddB},

/// The ReduceMean passes, as MPLS_MEANS lists them.
constexpr MeanSpec kMeans[] = {MPLS_MEANS(MPLS_MEAN_SPEC)};

#undef MPLS_MEAN_SPEC
#undef MPLS_MEAN_SPEC_TwoPasses
#undef MPLS_MEAN_SPEC_OnePass

#define MPLS_GATE_MLP_NAME(reduce, expand, slices, hiddenSlices, outputSlices) MPLS_GATE_MLP_TECHNIQUE(expand),

/// The names of the techniques of the gates drawn in one pass, as MPLS_GATE_MLPS lists them, in the order of
/// MPLSLayers::kGateMlps.
constexpr const char *kGateMlpTechniques[] = {MPLS_GATE_MLPS(MPLS_GATE_MLP_NAME)};

#undef MPLS_GATE_MLP_NAME

static_assert(std::size(kGateMlpTechniques) == MPLSDetail::MPLSLayers::kGateMlps.size());

} // namespace

MPLSOpsEffect::MPLSOpsEffect() : effect_(makeMPLSEffect())
{
    meanPasses_.reserve(std::size(kMeans));
    for (const MeanSpec &spec : kMeans)
    {
        meanPasses_.push_back(MeanPass{
            .mean = spec.mean ? requireTechnique(effect_.effect, spec.mean) : nullptr,
            .columnSum = spec.columnSum ? requireTechnique(effect_.effect, spec.columnSum) : nullptr,
            .rowMean = spec.rowMean ? requireTechnique(effect_.effect, spec.rowMean) : nullptr,
            .width = spec.width,
            .height = spec.height,
            .slices = spec.slices,
            .addsB = spec.addsB,
        });
    }

    gateMlpTechniques_.assign(kLayers.size(), nullptr);
    for (std::size_t index = 0; index < std::size(kGateMlpTechniques); ++index)
    {
        gateMlpTechniques_[kGateMlps[index].expand] = requireTechnique(effect_.effect, kGateMlpTechniques[index]);
    }

    // One technique (named after the layer) and one weight and bias texture per layer. Weights are
    // RGBA16F, which holds them exactly; the generated arrays are rows of IEEE half texels without
    // padding, as gs_texture_create() reads them. Shaders read them as floats.
    layerTextures_.reserve(kLayers.size());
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
        LayerTextures &textures = layerTextures_.emplace_back();
        textures.weights.reset(
            gs_texture_create(shape.weightsWidth, shape.weightsHeight, GS_RGBA16F, 1, &weightsData, 0));
        textures.bias.reset(gs_texture_create(shape.biasWidth, 1, GS_RGBA16F, 1, &biasData, 0));
        if (!textures.weights || !textures.bias)
        {
            throw MPLSLayerError(MPLSLayerError::Reason::kWeightTexturesNotCreated, name);
        }
    }

    input_.texture.reset(gs_texture_create(kModelWidth, kModelHeight, GS_BGRA, 1, nullptr, GS_RENDER_TARGET));
    input_.width = kModelWidth;
    input_.height = kModelHeight;
    input_.slices = 1;
    // The compositor only compares the foreground probability with the threshold, so 8 bits are
    // enough.
    probability_.reset(gs_texture_create(kModelWidth, kModelHeight, GS_R8, 1, nullptr, GS_RENDER_TARGET));
    if (!input_.texture || !probability_)
    {
        throw std::runtime_error("Failed to create the MediaPipeLandscape textures");
    }
}

MPLSOpsEffect::~MPLSOpsEffect() noexcept = default;

auto MPLSOpsEffect::input() const noexcept -> const Tensor &
{
    return input_;
}

void MPLSOpsEffect::beginFrame() noexcept
{
    nextTensor_ = 0;
}

void MPLSOpsEffect::drawInput(gs_texture_t *image) noexcept
{
    drawPass("Draw", input_, PassTextures{.image = image});
}

auto MPLSOpsEffect::textureOf(const Tensor *tensor) noexcept -> gs_texture_t *
{
    return tensor ? static_cast<const EffectTensor *>(tensor)->texture.get() : nullptr;
}

auto MPLSOpsEffect::allocate(std::uint32_t width, std::uint32_t height, std::uint32_t slices) -> const EffectTensor &
{
    if (nextTensor_ == tensors_.size())
    {
        EffectTensor tensor;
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

    const EffectTensor &tensor = tensors_[nextTensor_++];
    if (tensor.width != width || tensor.height != height || tensor.slices != slices)
    {
        throw std::logic_error("MediaPipeLandscape tensor allocation sequence changed");
    }
    return tensor;
}

auto MPLSOpsEffect::meanPass(const Layer &reader, const Tensor &a, bool addsB) const -> const MeanPass &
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
auto MPLSOpsEffect::beginPass(const char *technique) noexcept -> bool
{
    if (failedTechnique_)
    {
        return false;
    }
    if (gs_effect_loop(effect_.effect, technique))
    {
        return true;
    }
    failedTechnique_ = technique;
    return false;
}

void MPLSOpsEffect::draw(const char *technique, gs_texture_t *target, std::uint32_t width, std::uint32_t height,
                         const PassTextures &textures) noexcept
{
    gs_set_render_target_with_color_space(target, nullptr, GS_CS_SRGB);
    gs_ortho(0.0F, static_cast<float>(width), 0.0F, static_cast<float>(height), -100.0F, 100.0F);
    gs_set_viewport(0, 0, toInt(width), toInt(height));
    for (bool pass = beginPass(technique); pass; pass = gs_effect_loop(effect_.effect, technique))
    {
        gs_effect_set_texture(effect_.epTensor, textures.tensor);
        gs_effect_set_texture(effect_.epScale, textures.scale);
        gs_effect_set_texture(effect_.epTensorB, textures.tensorB);
        gs_effect_set_texture(effect_.epScaleB, textures.scaleB);
        gs_effect_set_texture(effect_.epTensorR, textures.tensorR);
        gs_effect_set_texture(effect_.epWeights, textures.weights);
        gs_effect_set_texture(effect_.epBias, textures.bias);
        gs_effect_set_texture(effect_.epWeightsE, textures.weightsE);
        gs_effect_set_texture(effect_.epBiasE, textures.biasE);
        gs_effect_set_texture(effect_.epImage, textures.image);
        gs_draw_sprite(nullptr, 0, width, height);
    }
}

void MPLSOpsEffect::drawPass(const char *technique, const EffectTensor &output, const PassTextures &textures) noexcept
{
    draw(technique, output.texture.get(), output.width * output.slices, output.height, textures);
}

// The technique of a layer fixes all shapes, which MPLSNetwork has checked.
auto MPLSOpsEffect::run(const DenseOp &op) -> const Tensor &
{
    const LayerTextures &layer = layerTextures_[op.layer.index];
    const EffectTensor &output = allocate(op.layer.width, op.layer.height, op.layer.outputSlices);
    drawPass(op.layer.name, output,
             PassTextures{
                 .tensor = textureOf(&op.a),
                 .scale = textureOf(op.scale),
                 .tensorB = textureOf(op.b),
                 .scaleB = textureOf(op.scaleB),
                 .tensorR = textureOf(op.residual),
                 .weights = layer.weights.get(),
                 .bias = layer.bias.get(),
             });
    return output;
}

auto MPLSOpsEffect::run(const DepthwiseOp &op) -> const Tensor &
{
    const LayerTextures &layer = layerTextures_[op.layer.index];
    const EffectTensor &output = allocate(op.layer.width, op.layer.height, op.layer.outputSlices);
    drawPass(op.layer.name, output,
             PassTextures{.tensor = textureOf(&op.a), .weights = layer.weights.get(), .bias = layer.bias.get()});
    return output;
}

// The means of the slices of A, or of A + B, by the techniques for the shape of A (kMeans): in one pass, or the
// column sums and then the means of the rows.
auto MPLSOpsEffect::mean(const Layer &reader, const Tensor &a, const Tensor *b) -> const EffectTensor &
{
    const MeanPass &pass = meanPass(reader, a, b != nullptr);
    if (pass.mean)
    {
        const EffectTensor &output = allocate(1, 1, a.slices);
        drawPass(pass.mean, output, PassTextures{.tensor = textureOf(&a), .tensorB = textureOf(b)});
        return output;
    }

    const EffectTensor &columns = allocate(a.width * a.slices, 1, 1);
    drawPass(pass.columnSum, columns, PassTextures{.tensor = textureOf(&a), .tensorB = textureOf(b)});

    const EffectTensor &output = allocate(1, 1, a.slices);
    drawPass(pass.rowMean, output, PassTextures{.tensor = columns.texture.get()});
    return output;
}

// The means, then reduce and expand in one pass for a gate of kGateMlps, or a pass per layer for the others.
auto MPLSOpsEffect::run(const GateOp &op) -> const Tensor &
{
    const Layer &first = op.reduce ? *op.reduce : op.expand;
    const EffectTensor &means = mean(first, op.a, op.b);
    if (!op.reduce)
    {
        return run(DenseOp{.layer = op.expand, .a = means});
    }

    const char *const technique = gateMlpTechniques_[op.expand.index];
    if (!technique)
    {
        return run(DenseOp{.layer = op.expand, .a = run(DenseOp{.layer = *op.reduce, .a = means})});
    }

    const LayerTextures &reduce = layerTextures_[op.reduce->index];
    const LayerTextures &expand = layerTextures_[op.expand.index];
    const EffectTensor &output = allocate(1, 1, op.expand.outputSlices);
    drawPass(technique, output,
             PassTextures{
                 .tensor = means.texture.get(),
                 .weights = reduce.weights.get(),
                 .bias = reduce.bias.get(),
                 .weightsE = expand.weights.get(),
                 .biasE = expand.bias.get(),
             });
    return output;
}

void MPLSOpsEffect::run(const DeconvOp &op)
{
    const LayerTextures &layer = layerTextures_[op.layer.index];
    draw(op.layer.name, probability_.get(), op.layer.width, op.layer.height,
         PassTextures{.tensor = textureOf(&op.a), .weights = layer.weights.get(), .bias = layer.bias.get()});
}

auto MPLSOpsEffect::wrap(gs_texture_t *texture) noexcept -> EffectImage
{
    EffectImage image;
    image.texture = texture;
    image.width = texture ? gs_texture_get_width(texture) : 0;
    image.height = texture ? gs_texture_get_height(texture) : 0;
    return image;
}

auto MPLSOpsEffect::textureOf(const Image &image) noexcept -> gs_texture_t *
{
    return static_cast<const EffectImage &>(image).texture;
}

auto MPLSOpsEffect::createImage(std::uint32_t width, std::uint32_t height, Format format) -> std::unique_ptr<Image>
{
    auto image = std::make_unique<EffectImage>();
    gs_color_format colorFormat = GS_BGRA;
    switch (format)
    {
    case Format::kMask:
        colorFormat = GS_R8;
        break;
    case Format::kColor:
        colorFormat = GS_BGRA;
        break;
    case Format::kFloat:
        colorFormat = GS_RGBA32F;
        break;
    case Format::kHalf:
        colorFormat = GS_RGBA16F;
        break;
    }
    image->owned.reset(gs_texture_create(width, height, colorFormat, 1, nullptr, GS_RENDER_TARGET));
    if (!image->owned)
    {
        throw std::runtime_error("Failed to create a MPLSCompositor texture");
    }
    image->texture = image->owned.get();
    image->width = width;
    image->height = height;
    return image;
}

// MARK: - Compositor

namespace
{

void setTarget(gs_texture_t *target, std::uint32_t width, std::uint32_t height) noexcept
{
    gs_set_render_target_with_color_space(target, nullptr, GS_CS_SRGB);
    gs_ortho(0.0F, static_cast<float>(width), 0.0F, static_cast<float>(height), -100.0F, 100.0F);
    gs_set_viewport(0, 0, static_cast<int>(width), static_cast<int>(height));
}

} // namespace

// Each draw sets its parameters in the gs_effect_loop() body, right before gs_draw_sprite(); the end of the loop clears
// them all. The passes of prepare() draw without blending into their targets; the draws use the caller's target,
// projection and blend state.

void MPLSOpsEffect::run(const RefineMaskOp &op) noexcept
{
    gs_enable_blending(false);
    setTarget(textureOf(op.target), op.target.width, op.target.height);
    for (bool pass = beginPass("RefineMask"); pass; pass = gs_effect_loop(effect_.effect, "RefineMask"))
    {
        gs_effect_set_texture(effect_.epProbability, textureOf(op.probability));
        gs_effect_set_texture(effect_.epImage, nullptr);
        gs_effect_set_texture(effect_.epBlurred, nullptr);
        gs_effect_set_texture(effect_.epMask, nullptr);
        gs_effect_set_float(effect_.epThreshold, op.threshold);
        gs_effect_set_int(effect_.epMaskWidth, static_cast<int>(op.probability.width));
        gs_effect_set_int(effect_.epMaskHeight, static_cast<int>(op.probability.height));
        gs_draw_sprite(nullptr, 0, op.target.width, op.target.height);
    }
}

void MPLSOpsEffect::run(const CopyMaskOp &op) noexcept
{
    gs_enable_blending(false);
    setTarget(textureOf(op.target), op.target.width, op.target.height);
    for (bool pass = beginPass("CopyMask"); pass; pass = gs_effect_loop(effect_.effect, "CopyMask"))
    {
        gs_effect_set_texture(effect_.epProbability, textureOf(op.probability));
        gs_effect_set_texture(effect_.epImage, nullptr);
        gs_effect_set_texture(effect_.epBlurred, nullptr);
        gs_effect_set_texture(effect_.epMask, nullptr);
        gs_draw_sprite(nullptr, 0, op.target.width, op.target.height);
    }
}

void MPLSOpsEffect::run(const GuideOp &op) noexcept
{
    gs_enable_blending(false);
    setTarget(textureOf(op.target), op.target.width, op.target.height);
    for (bool pass = beginPass("Guide"); pass; pass = gs_effect_loop(effect_.effect, "Guide"))
    {
        gs_effect_set_texture(effect_.epImage, textureOf(op.frame));
        gs_effect_set_texture(effect_.epProbability, textureOf(op.probability));
        gs_effect_set_texture(effect_.epBlurred, nullptr);
        gs_effect_set_texture(effect_.epMask, nullptr);
        gs_effect_set_texture(effect_.epGuide, nullptr);
        gs_effect_set_float(effect_.epThreshold, op.threshold);
        gs_draw_sprite(nullptr, 0, op.target.width, op.target.height);
    }
}

void MPLSOpsEffect::run(const BoxFilterOp &op) noexcept
{
    gs_enable_blending(false);
    setTarget(textureOf(op.target), op.target.width, op.target.height);
    const char *const technique = op.vertical ? "BoxFilterVertical" : "BoxFilterHorizontal";
    for (bool pass = beginPass(technique); pass; pass = gs_effect_loop(effect_.effect, technique))
    {
        gs_effect_set_texture(effect_.epGuide, textureOf(op.source));
        gs_effect_set_texture(effect_.epImage, nullptr);
        gs_effect_set_texture(effect_.epBlurred, nullptr);
        gs_effect_set_texture(effect_.epMask, nullptr);
        gs_effect_set_texture(effect_.epProbability, nullptr);
        gs_effect_set_int(effect_.epMaskWidth, static_cast<int>(op.source.width));
        gs_effect_set_int(effect_.epMaskHeight, static_cast<int>(op.source.height));
        gs_effect_set_float(effect_.epBoxRadius, static_cast<float>(op.radius));
        gs_draw_sprite(nullptr, 0, op.target.width, op.target.height);
    }
}

void MPLSOpsEffect::run(const GuidedCoefficientsOp &op) noexcept
{
    gs_enable_blending(false);
    setTarget(textureOf(op.target), op.target.width, op.target.height);
    for (bool pass = beginPass("GuidedCoefficients"); pass; pass = gs_effect_loop(effect_.effect, "GuidedCoefficients"))
    {
        gs_effect_set_texture(effect_.epGuide, textureOf(op.means));
        gs_effect_set_texture(effect_.epImage, nullptr);
        gs_effect_set_texture(effect_.epBlurred, nullptr);
        gs_effect_set_texture(effect_.epMask, nullptr);
        gs_effect_set_texture(effect_.epProbability, nullptr);
        gs_effect_set_int(effect_.epMaskWidth, static_cast<int>(op.means.width));
        gs_effect_set_int(effect_.epMaskHeight, static_cast<int>(op.means.height));
        gs_effect_set_float(effect_.epEps, op.eps);
        gs_draw_sprite(nullptr, 0, op.target.width, op.target.height);
    }
}

void MPLSOpsEffect::run(const GuidedFinalizeOp &op) noexcept
{
    gs_enable_blending(false);
    setTarget(textureOf(op.target), op.target.width, op.target.height);
    for (bool pass = beginPass("GuidedFinalize"); pass; pass = gs_effect_loop(effect_.effect, "GuidedFinalize"))
    {
        gs_effect_set_texture(effect_.epImage, textureOf(op.frame));
        gs_effect_set_texture(effect_.epGuide, textureOf(op.coefficients));
        gs_effect_set_texture(effect_.epBlurred, nullptr);
        gs_effect_set_texture(effect_.epMask, nullptr);
        gs_effect_set_texture(effect_.epProbability, nullptr);
        gs_draw_sprite(nullptr, 0, op.target.width, op.target.height);
    }
}

void MPLSOpsEffect::run(const DownsampleOp &op) noexcept
{
    gs_enable_blending(false);
    vec2 halfPixel;
    vec2_set(&halfPixel, op.halfPixel[0], op.halfPixel[1]);
    setTarget(textureOf(op.target), op.target.width, op.target.height);
    for (bool pass = beginPass("Downsample"); pass; pass = gs_effect_loop(effect_.effect, "Downsample"))
    {
        gs_effect_set_texture(effect_.epImage, textureOf(op.source));
        gs_effect_set_texture(effect_.epBlurred, nullptr);
        gs_effect_set_texture(effect_.epMask, nullptr);
        gs_effect_set_texture(effect_.epProbability, nullptr);
        gs_effect_set_vec2(effect_.epHalfPixel, &halfPixel);
        gs_draw_sprite(nullptr, 0, op.target.width, op.target.height);
    }
}

void MPLSOpsEffect::run(const UpsampleOp &op) noexcept
{
    gs_enable_blending(false);
    vec2 halfPixel;
    vec2_set(&halfPixel, op.halfPixel[0], op.halfPixel[1]);
    setTarget(textureOf(op.target), op.target.width, op.target.height);
    for (bool pass = beginPass("Upsample"); pass; pass = gs_effect_loop(effect_.effect, "Upsample"))
    {
        gs_effect_set_texture(effect_.epBlurred, textureOf(op.lower));
        gs_effect_set_texture(effect_.epImage, textureOf(op.unblurred));
        gs_effect_set_texture(effect_.epMask, textureOf(op.mask));
        gs_effect_set_texture(effect_.epProbability, nullptr);
        gs_effect_set_float(effect_.epFocusPoint, op.focusPoint);
        gs_effect_set_vec2(effect_.epHalfPixel, &halfPixel);
        gs_effect_set_float(effect_.epStrength, op.strength);
        gs_effect_set_float(effect_.epLevelOffset, op.levelOffset);
        gs_effect_set_float(effect_.epLevelScale, op.levelScale);
        gs_effect_set_float(effect_.epThreshold, op.threshold);
        gs_draw_sprite(nullptr, 0, op.target.width, op.target.height);
    }
}

// The frame and the background are read decoded, and the composite is written encoded, as OBS stores a frame rendered
// in the sRGB color space.
void MPLSOpsEffect::run(const ReplaceBackgroundOp &op) noexcept
{
    gs_enable_blending(false);
    vec4 region;
    vec4_set(&region, op.region[0], op.region[1], op.region[2], op.region[3]);
    setTarget(textureOf(op.target), op.target.width, op.target.height);
    const bool previousFramebufferSrgb = gs_framebuffer_srgb_enabled();
    gs_enable_framebuffer_srgb(true);
    for (bool pass = beginPass("ReplaceBackground"); pass; pass = gs_effect_loop(effect_.effect, "ReplaceBackground"))
    {
        gs_effect_set_texture_srgb(effect_.epImage, textureOf(op.frame));
        gs_effect_set_texture_srgb(effect_.epBackground, textureOf(op.background));
        gs_effect_set_texture(effect_.epMask, textureOf(op.mask));
        gs_effect_set_texture(effect_.epBlurred, nullptr);
        gs_effect_set_texture(effect_.epProbability, nullptr);
        gs_effect_set_texture(effect_.epGuide, nullptr);
        gs_effect_set_float(effect_.epThreshold, op.threshold);
        gs_effect_set_vec4(effect_.epBackgroundRegion, &region);
        gs_draw_sprite(nullptr, 0, op.target.width, op.target.height);
    }
    gs_enable_framebuffer_srgb(previousFramebufferSrgb);
}

// As render_filter_tex() draws an sRGB-aware filter: the sources and filters before this one premultiplied the frame in
// linear space, so it is decoded before straightAlpha() divides it, and the output is blended in linear space as theirs
// is.
void MPLSOpsEffect::run(const RemoveBackgroundOp &op) noexcept
{
    const bool previousFramebufferSrgb = gs_framebuffer_srgb_enabled();
    gs_enable_framebuffer_srgb(true);
    for (bool pass = beginPass("RemoveBackground"); pass; pass = gs_effect_loop(effect_.effect, "RemoveBackground"))
    {
        gs_effect_set_texture_srgb(effect_.epImage, textureOf(op.frame));
        gs_effect_set_texture(effect_.epMask, textureOf(op.mask));
        gs_effect_set_texture(effect_.epBlurred, nullptr);
        gs_effect_set_texture(effect_.epProbability, nullptr);
        gs_effect_set_texture(effect_.epGuide, nullptr);
        gs_effect_set_float(effect_.epThreshold, op.threshold);
        gs_draw_sprite(nullptr, 0, op.frame.width, op.frame.height);
    }
    gs_enable_framebuffer_srgb(previousFramebufferSrgb);
}

void MPLSOpsEffect::run(const DrawFrameOp &op) noexcept
{
    const bool previousFramebufferSrgb = gs_framebuffer_srgb_enabled();
    gs_enable_framebuffer_srgb(true);
    for (bool pass = beginPass("DrawFrame"); pass; pass = gs_effect_loop(effect_.effect, "DrawFrame"))
    {
        gs_effect_set_texture_srgb(effect_.epImage, textureOf(op.frame));
        gs_effect_set_texture(effect_.epBlurred, nullptr);
        gs_effect_set_texture(effect_.epMask, nullptr);
        gs_effect_set_texture(effect_.epProbability, nullptr);
        gs_draw_sprite(nullptr, 0, op.frame.width, op.frame.height);
    }
    gs_enable_framebuffer_srgb(previousFramebufferSrgb);
}

void MPLSOpsEffect::run(const DrawBlurredOp &op) noexcept
{
    const bool previousFramebufferSrgb = gs_framebuffer_srgb_enabled();
    gs_enable_framebuffer_srgb(true);
    for (bool pass = beginPass("DrawBlurred"); pass; pass = gs_effect_loop(effect_.effect, "DrawBlurred"))
    {
        gs_effect_set_texture_srgb(effect_.epImage, textureOf(op.frame));
        gs_effect_set_texture_srgb(effect_.epBlurred, textureOf(op.blurred));
        gs_effect_set_texture(effect_.epMask, textureOf(op.mask));
        gs_effect_set_texture(effect_.epProbability, nullptr);
        gs_effect_set_float(effect_.epFocusPoint, op.focusPoint);
        gs_effect_set_float(effect_.epStrength, op.strength);
        gs_effect_set_float(effect_.epLevelOffset, op.levelOffset);
        gs_effect_set_float(effect_.epLevelScale, op.levelScale);
        gs_effect_set_float(effect_.epThreshold, op.threshold);
        gs_draw_sprite(nullptr, 0, op.frame.width, op.frame.height);
    }
    gs_enable_framebuffer_srgb(previousFramebufferSrgb);
}

} // namespace BackgroundRemoval
