// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "MaskCompositorOpsEffect.hpp"

#include "MaskCompositorCodeHLSL.hpp"

#include <memory>
#include <stdexcept>
#include <string>

#include <graphics/vec2.h>
#include <util/bmem.h>

namespace BackgroundRemoval
{

namespace
{

// The declarations and the vertex shader of the effect, before MaskCompositorCodeHLSL::kPixelShaders.
// clang-format off
constexpr char kMaskCompositorEffectBegin[] = R"EFFECT(
/*
 * Terms
 *
 * Probability
 *   The foreground probability in [0, 1] in the red channel, of maskWidth x maskHeight texels.
 * Mask
 *   The refined probability: the share of the foreground in the 5x5 window around each texel, of
 *   the same size. It is sampled bilinearly at the uv of the fragment.
 * Foreground
 *   Where the mask is at least 0.5. The test is binary, so scaling all four channels by it is
 *   correct for both premultiplied and straight alpha.
 * Level k
 *   Level k of the blur pyramid: level 0 is the frame, and each level is half the size of the one
 *   above it, rounded up.
 */

uniform float4x4 ViewProj;

uniform texture2d image;
uniform texture2d blurred;
uniform texture2d mask;
uniform texture2d probability;

uniform float threshold;
uniform int maskWidth;
uniform int maskHeight;
uniform float2 halfPixel;
uniform float strength;
uniform float focusPoint;
uniform float levelOffset;
uniform float levelScale;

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

/// The techniques of the passes, after MaskCompositorCodeHLSL::kPixelShaders.
constexpr char kMaskCompositorEffectTechniques[] = R"EFFECT(
technique RefineMask { pass { vertex_shader = VSDefault(v_in); pixel_shader = PS_RefineMask(v_in); } }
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
        throw MaskCompositorEffectError(MaskCompositorEffectError::Missing::kParameter, name);
    }
    return param;
}

// gs_effect_loop() draws nothing when a technique is missing, so check the names up front.
void requireTechnique(gs_effect_t *effect, const char *name)
{
    if (!gs_effect_get_technique(effect, name))
    {
        throw MaskCompositorEffectError(MaskCompositorEffectError::Missing::kTechnique, name);
    }
}

void setTarget(gs_texture_t *target, std::uint32_t width, std::uint32_t height) noexcept
{
    gs_set_render_target_with_color_space(target, nullptr, GS_CS_SRGB);
    gs_ortho(0.0F, static_cast<float>(width), 0.0F, static_cast<float>(height), -100.0F, 100.0F);
    gs_set_viewport(0, 0, static_cast<int>(width), static_cast<int>(height));
}

} // namespace

MaskCompositorEffect::MaskCompositorEffect(gs_effect_t *effect)
    : effect(effect), epImage(requireParam(effect, "image")), epBlurred(requireParam(effect, "blurred")),
      epMask(requireParam(effect, "mask")), epProbability(requireParam(effect, "probability")),
      epThreshold(requireParam(effect, "threshold")), epMaskWidth(requireParam(effect, "maskWidth")),
      epMaskHeight(requireParam(effect, "maskHeight")), epHalfPixel(requireParam(effect, "halfPixel")),
      epStrength(requireParam(effect, "strength")), epFocusPoint(requireParam(effect, "focusPoint")),
      epLevelOffset(requireParam(effect, "levelOffset")), epLevelScale(requireParam(effect, "levelScale"))
{
    for (const char *technique :
         {"RefineMask", "RemoveBackground", "Downsample", "Upsample", "DrawFrame", "DrawBlurred"})
    {
        requireTechnique(effect, technique);
    }
}

const MaskCompositorEffect &makeMaskCompositorEffect()
{
    static char *s_pErrorString = nullptr;
    static const std::string s_code = std::string(kMaskCompositorEffectBegin) + MaskCompositorCodeHLSL::kPixelShaders +
                                      kMaskCompositorEffectTechniques;
    static gs_effect_t *s_effect = gs_effect_create(s_code.c_str(), "kMaskCompositorEffectCode", &s_pErrorString);
    static std::unique_ptr<char, void (*)(void *)> s_errorString(s_pErrorString, &bfree);
    if (!s_effect)
    {
        throw std::runtime_error(s_pErrorString ? s_pErrorString : "Unknown error");
    }
    static const MaskCompositorEffect s_maskCompositorEffect(s_effect);
    return s_maskCompositorEffect;
}

auto MaskCompositorOpsEffect::wrap(gs_texture_t *texture) noexcept -> EffectImage
{
    EffectImage image;
    image.texture = texture;
    image.width = texture ? gs_texture_get_width(texture) : 0;
    image.height = texture ? gs_texture_get_height(texture) : 0;
    return image;
}

auto MaskCompositorOpsEffect::textureOf(const Image &image) noexcept -> gs_texture_t *
{
    return static_cast<const EffectImage &>(image).texture;
}

MaskCompositorOpsEffect::MaskCompositorOpsEffect() : effect_(makeMaskCompositorEffect())
{
}

auto MaskCompositorOpsEffect::createImage(std::uint32_t width, std::uint32_t height, Format format)
    -> std::unique_ptr<Image>
{
    auto image = std::make_unique<EffectImage>();
    image->owned.reset(
        gs_texture_create(width, height, format == Format::kMask ? GS_R8 : GS_BGRA, 1, nullptr, GS_RENDER_TARGET));
    if (!image->owned)
    {
        throw std::runtime_error("Failed to create a MaskCompositor texture");
    }
    image->texture = image->owned.get();
    image->width = width;
    image->height = height;
    return image;
}

// Each draw sets its parameters in the gs_effect_loop() body, right before gs_draw_sprite(); the end of the loop clears
// them all. The passes of prepare() draw without blending into their targets; the draws use the caller's target,
// projection and blend state.

void MaskCompositorOpsEffect::run(const RefineMaskOp &op) noexcept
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

void MaskCompositorOpsEffect::run(const DownsampleOp &op) noexcept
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

void MaskCompositorOpsEffect::run(const UpsampleOp &op) noexcept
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
        gs_draw_sprite(nullptr, 0, op.target.width, op.target.height);
    }
}

// As render_filter_tex() draws an sRGB-aware filter: the sources and filters before this one premultiplied the frame in
// linear space, so it is decoded before straightAlpha() divides it, and the output is blended in linear space as theirs
// is.
void MaskCompositorOpsEffect::run(const RemoveBackgroundOp &op) noexcept
{
    const bool previousFramebufferSrgb = gs_framebuffer_srgb_enabled();
    gs_enable_framebuffer_srgb(true);
    while (gs_effect_loop(effect_.effect, "RemoveBackground"))
    {
        gs_effect_set_texture_srgb(effect_.epImage, textureOf(op.frame));
        gs_effect_set_texture(effect_.epMask, textureOf(op.mask));
        gs_effect_set_texture(effect_.epBlurred, nullptr);
        gs_effect_set_texture(effect_.epProbability, nullptr);
        gs_draw_sprite(nullptr, 0, op.frame.width, op.frame.height);
    }
    gs_enable_framebuffer_srgb(previousFramebufferSrgb);
}

void MaskCompositorOpsEffect::run(const DrawFrameOp &op) noexcept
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

void MaskCompositorOpsEffect::run(const DrawBlurredOp &op) noexcept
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
        gs_draw_sprite(nullptr, 0, op.frame.width, op.frame.height);
    }
    gs_enable_framebuffer_srgb(previousFramebufferSrgb);
}

} // namespace BackgroundRemoval
