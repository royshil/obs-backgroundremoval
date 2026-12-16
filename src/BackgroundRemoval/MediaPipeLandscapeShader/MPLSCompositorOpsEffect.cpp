// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "MPLSCompositorOpsEffect.hpp"

#include "MPLSCompositorCodeHLSL.hpp"

#include <memory>
#include <stdexcept>
#include <string>

#include <graphics/vec2.h>
#include <util/bmem.h>

namespace BackgroundRemoval
{

namespace
{

// The declarations and the vertex shader of the effect, before MPLSCompositorCodeHLSL::kPixelShaders.
// clang-format off
constexpr char kMPLSCompositorEffectBegin[] = R"EFFECT(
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
 * Level k
 *   Level k of the blur pyramid: level 0 is the frame, and each level is half the size of the one
 *   above it, rounded up.
 */

uniform float4x4 ViewProj;

uniform texture2d image;
uniform texture2d blurred;
uniform texture2d mask;
uniform texture2d probability;
uniform texture2d guide;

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

/// The techniques of the passes, after MPLSCompositorCodeHLSL::kPixelShaders.
constexpr char kMPLSCompositorEffectTechniques[] = R"EFFECT(
technique RefineMask { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_RefineMask(v_in); } }
technique CopyMask { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_CopyMask(v_in); } }
technique Guide { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_Guide(v_in); } }
technique BoxFilterHorizontal { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_BoxFilterHorizontal(v_in); } }
technique BoxFilterVertical { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_BoxFilterVertical(v_in); } }
technique GuidedCoefficients { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_GuidedCoefficients(v_in); } }
technique GuidedFinalize { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_GuidedFinalize(v_in); } }
technique RemoveBackground { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_RemoveBackground(v_in); } }
technique Downsample { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_Downsample(v_in); } }
technique Upsample { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_Upsample(v_in); } }
technique DrawFrame { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_DrawFrame(v_in); } }
technique DrawBlurred { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_DrawBlurred(v_in); } }
)EFFECT";
// clang-format on

auto requireParam(gs_effect_t *effect, const char *name) -> gs_eparam_t *
{
    gs_eparam_t *const param = gs_effect_get_param_by_name(effect, name);
    if (!param)
    {
        throw MPLSCompositorEffectError(MPLSCompositorEffectError::Missing::kParameter, name);
    }
    return param;
}

// gs_effect_loop() draws nothing when a technique is missing, so check the names up front.
void requireTechnique(gs_effect_t *effect, const char *name)
{
    if (!gs_effect_get_technique(effect, name))
    {
        throw MPLSCompositorEffectError(MPLSCompositorEffectError::Missing::kTechnique, name);
    }
}

void setTarget(gs_texture_t *target, std::uint32_t width, std::uint32_t height) noexcept
{
    gs_set_render_target_with_color_space(target, nullptr, GS_CS_SRGB);
    gs_ortho(0.0F, static_cast<float>(width), 0.0F, static_cast<float>(height), -100.0F, 100.0F);
    gs_set_viewport(0, 0, static_cast<int>(width), static_cast<int>(height));
}

} // namespace

MPLSCompositorEffect::MPLSCompositorEffect(gs_effect_t *effect)
    : effect(effect), epImage(requireParam(effect, "image")), epBlurred(requireParam(effect, "blurred")),
      epMask(requireParam(effect, "mask")), epProbability(requireParam(effect, "probability")),
      epThreshold(requireParam(effect, "threshold")), epMaskWidth(requireParam(effect, "maskWidth")),
      epMaskHeight(requireParam(effect, "maskHeight")), epHalfPixel(requireParam(effect, "halfPixel")),
      epStrength(requireParam(effect, "strength")), epFocusPoint(requireParam(effect, "focusPoint")),
      epLevelOffset(requireParam(effect, "levelOffset")), epLevelScale(requireParam(effect, "levelScale")),
      epGuide(requireParam(effect, "guide")), epEps(requireParam(effect, "eps")),
      epBoxRadius(requireParam(effect, "boxRadius"))
{
    for (const char *technique :
         {"RefineMask", "CopyMask", "Guide", "BoxFilterHorizontal", "BoxFilterVertical", "GuidedCoefficients",
          "GuidedFinalize", "RemoveBackground", "Downsample", "Upsample", "DrawFrame", "DrawBlurred"})
    {
        requireTechnique(effect, technique);
    }
}

const MPLSCompositorEffect &makeMPLSCompositorEffect()
{
    static char *s_pErrorString = nullptr;
    static const std::string s_code = std::string(kMPLSCompositorEffectBegin) + MPLSCompositorCodeHLSL::kPixelShaders +
                                      kMPLSCompositorEffectTechniques;
    static gs_effect_t *s_effect = gs_effect_create(s_code.c_str(), "kMPLSCompositorEffectCode", &s_pErrorString);
    static std::unique_ptr<char, void (*)(void *)> s_errorString(s_pErrorString, &bfree);
    if (!s_effect)
    {
        throw std::runtime_error(s_pErrorString ? s_pErrorString : "Unknown error");
    }
    static const MPLSCompositorEffect s_maskCompositorEffect(s_effect);
    return s_maskCompositorEffect;
}

auto MPLSCompositorOpsEffect::wrap(gs_texture_t *texture) noexcept -> EffectImage
{
    EffectImage image;
    image.texture = texture;
    image.width = texture ? gs_texture_get_width(texture) : 0;
    image.height = texture ? gs_texture_get_height(texture) : 0;
    return image;
}

auto MPLSCompositorOpsEffect::textureOf(const Image &image) noexcept -> gs_texture_t *
{
    return static_cast<const EffectImage &>(image).texture;
}

MPLSCompositorOpsEffect::MPLSCompositorOpsEffect() : effect_(makeMPLSCompositorEffect())
{
}

auto MPLSCompositorOpsEffect::createImage(std::uint32_t width, std::uint32_t height, Format format)
    -> std::unique_ptr<Image>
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

// Each draw sets its parameters in the gs_effect_loop() body, right before gs_draw_sprite(); the end of the loop clears
// them all. The passes of prepare() draw without blending into their targets; the draws use the caller's target,
// projection and blend state.

void MPLSCompositorOpsEffect::run(const RefineMaskOp &op) noexcept
{
    gs_enable_blending(false);
    setTarget(textureOf(op.target), op.target.width, op.target.height);
    while (gs_effect_loop(effect_.effect, "RefineMask"))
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

void MPLSCompositorOpsEffect::run(const CopyMaskOp &op) noexcept
{
    gs_enable_blending(false);
    setTarget(textureOf(op.target), op.target.width, op.target.height);
    while (gs_effect_loop(effect_.effect, "CopyMask"))
    {
        gs_effect_set_texture(effect_.epProbability, textureOf(op.probability));
        gs_effect_set_texture(effect_.epImage, nullptr);
        gs_effect_set_texture(effect_.epBlurred, nullptr);
        gs_effect_set_texture(effect_.epMask, nullptr);
        gs_draw_sprite(nullptr, 0, op.target.width, op.target.height);
    }
}

void MPLSCompositorOpsEffect::run(const GuideOp &op) noexcept
{
    gs_enable_blending(false);
    setTarget(textureOf(op.target), op.target.width, op.target.height);
    while (gs_effect_loop(effect_.effect, "Guide"))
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

void MPLSCompositorOpsEffect::run(const BoxFilterOp &op) noexcept
{
    gs_enable_blending(false);
    setTarget(textureOf(op.target), op.target.width, op.target.height);
    while (gs_effect_loop(effect_.effect, op.vertical ? "BoxFilterVertical" : "BoxFilterHorizontal"))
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

void MPLSCompositorOpsEffect::run(const GuidedCoefficientsOp &op) noexcept
{
    gs_enable_blending(false);
    setTarget(textureOf(op.target), op.target.width, op.target.height);
    while (gs_effect_loop(effect_.effect, "GuidedCoefficients"))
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

void MPLSCompositorOpsEffect::run(const GuidedFinalizeOp &op) noexcept
{
    gs_enable_blending(false);
    setTarget(textureOf(op.target), op.target.width, op.target.height);
    while (gs_effect_loop(effect_.effect, "GuidedFinalize"))
    {
        gs_effect_set_texture(effect_.epImage, textureOf(op.frame));
        gs_effect_set_texture(effect_.epGuide, textureOf(op.coefficients));
        gs_effect_set_texture(effect_.epBlurred, nullptr);
        gs_effect_set_texture(effect_.epMask, nullptr);
        gs_effect_set_texture(effect_.epProbability, nullptr);
        gs_draw_sprite(nullptr, 0, op.target.width, op.target.height);
    }
}

void MPLSCompositorOpsEffect::run(const DownsampleOp &op) noexcept
{
    gs_enable_blending(false);
    vec2 halfPixel;
    vec2_set(&halfPixel, op.halfPixel[0], op.halfPixel[1]);
    setTarget(textureOf(op.target), op.target.width, op.target.height);
    while (gs_effect_loop(effect_.effect, "Downsample"))
    {
        gs_effect_set_texture(effect_.epImage, textureOf(op.source));
        gs_effect_set_texture(effect_.epBlurred, nullptr);
        gs_effect_set_texture(effect_.epMask, nullptr);
        gs_effect_set_texture(effect_.epProbability, nullptr);
        gs_effect_set_vec2(effect_.epHalfPixel, &halfPixel);
        gs_draw_sprite(nullptr, 0, op.target.width, op.target.height);
    }
}

void MPLSCompositorOpsEffect::run(const UpsampleOp &op) noexcept
{
    gs_enable_blending(false);
    vec2 halfPixel;
    vec2_set(&halfPixel, op.halfPixel[0], op.halfPixel[1]);
    setTarget(textureOf(op.target), op.target.width, op.target.height);
    while (gs_effect_loop(effect_.effect, "Upsample"))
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

// As render_filter_tex() draws an sRGB-aware filter: the sources and filters before this one premultiplied the frame in
// linear space, so it is decoded before straightAlpha() divides it, and the output is blended in linear space as theirs
// is.
void MPLSCompositorOpsEffect::run(const RemoveBackgroundOp &op) noexcept
{
    const bool previousFramebufferSrgb = gs_framebuffer_srgb_enabled();
    gs_enable_framebuffer_srgb(true);
    while (gs_effect_loop(effect_.effect, "RemoveBackground"))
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

void MPLSCompositorOpsEffect::run(const DrawFrameOp &op) noexcept
{
    const bool previousFramebufferSrgb = gs_framebuffer_srgb_enabled();
    gs_enable_framebuffer_srgb(true);
    while (gs_effect_loop(effect_.effect, "DrawFrame"))
    {
        gs_effect_set_texture_srgb(effect_.epImage, textureOf(op.frame));
        gs_effect_set_texture(effect_.epBlurred, nullptr);
        gs_effect_set_texture(effect_.epMask, nullptr);
        gs_effect_set_texture(effect_.epProbability, nullptr);
        gs_draw_sprite(nullptr, 0, op.frame.width, op.frame.height);
    }
    gs_enable_framebuffer_srgb(previousFramebufferSrgb);
}

void MPLSCompositorOpsEffect::run(const DrawBlurredOp &op) noexcept
{
    const bool previousFramebufferSrgb = gs_framebuffer_srgb_enabled();
    gs_enable_framebuffer_srgb(true);
    while (gs_effect_loop(effect_.effect, "DrawBlurred"))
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
