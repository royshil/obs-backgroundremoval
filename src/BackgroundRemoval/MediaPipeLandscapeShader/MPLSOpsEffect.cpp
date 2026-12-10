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

#include <util/bmem.h>

#include "MPLSCodeHLSL.hpp"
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

// The effect source of MediaPipe Selfie Segmenter (landscape) is kDeclarations, the HLSL functions of
// MPLSCodeHLSL::kFunctions, then kPasses: a pixel shader and a technique per pass. The passes of the layers come from
// MPLS_LAYERS (MPLSLayers.hpp), named after the ONNX initializers (conv2_1 for conv2_1.weight).

// The uniforms, the sampler and the vertex shader.
// clang-format off
constexpr char kDeclarations[] = R"EFFECT(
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

// The effect source, joined once.
auto makeEffectCode() -> std::string
{
    std::string code(kDeclarations);
    code += MPLSDetail::MPLSCodeHLSL::kFunctions;
    code += kPasses;
    return code;
}

auto requireParam(gs_effect_t *effect, const char *name) -> gs_eparam_t *
{
    gs_eparam_t *const param = gs_effect_get_param_by_name(effect, name);
    if (!param)
    {
        throw MPLSEffectError(MPLSEffectError::Missing::kParameter, name);
    }
    return param;
}

} // namespace

MPLSEffect::MPLSEffect(gs_effect_t *effect)
    : effect(effect), epTensor(requireParam(effect, "tensor")), epScale(requireParam(effect, "scale")),
      epTensorB(requireParam(effect, "tensorB")), epScaleB(requireParam(effect, "scaleB")),
      epTensorR(requireParam(effect, "tensorR")), epWeights(requireParam(effect, "weights")),
      epBias(requireParam(effect, "bias")), epWeightsE(requireParam(effect, "weightsE")),
      epBiasE(requireParam(effect, "biasE")), epImage(requireParam(effect, "image"))
{
    // gs_effect_loop() draws nothing when a technique is missing. The per-layer techniques are
    // checked by MPLSOpsEffect.
    if (!gs_effect_get_technique(effect, "Draw"))
    {
        throw MPLSEffectError(MPLSEffectError::Missing::kTechnique, "Draw");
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
        throw std::runtime_error(s_pErrorString ? s_pErrorString : "Unknown error");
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
        throw MPLSEffectError(MPLSEffectError::Missing::kTechnique, name);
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
    // MaskCompositor only compares the foreground probability with the threshold, so 8 bits are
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
void MPLSOpsEffect::draw(const char *technique, gs_texture_t *target, std::uint32_t width, std::uint32_t height,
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

} // namespace BackgroundRemoval
