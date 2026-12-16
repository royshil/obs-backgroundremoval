// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <exception>
#include <memory>

#include <obs.h>

#include "MPLSCompositorOps.hpp"

namespace BackgroundRemoval
{

/// The effect of MPLSCompositor lacks a parameter or a technique, which only a broken build causes. The message is
/// fixed and the name of what is missing, a string literal, is kept apart (SP-00021).
class MPLSCompositorEffectError final : public std::exception
{
  public:
    enum class Missing
    {
        kParameter,
        kTechnique,
    };

    MPLSCompositorEffectError(const Missing missing, const char *const name) noexcept : missing_{missing}, name_{name}
    {
    }

    [[nodiscard]] auto what() const noexcept -> const char * override
    {
        return missing_ == Missing::kParameter ? "MPLSCompositor effect parameter is missing"
                                               : "MPLSCompositor effect technique is missing";
    }

    [[nodiscard]] auto missing() const noexcept -> Missing
    {
        return missing_;
    }

    [[nodiscard]] auto name() const noexcept -> const char *
    {
        return name_;
    }

  private:
    Missing missing_;
    const char *name_;
};

/// The effect MPLSCompositor draws with, and its parameters.
struct MPLSCompositorEffect final
{
    /// @throws MPLSCompositorEffectError when the effect lacks a technique or a parameter.
    explicit MPLSCompositorEffect(gs_effect_t *effect);

    MPLSCompositorEffect(const MPLSCompositorEffect &) = delete;
    auto operator=(const MPLSCompositorEffect &) -> MPLSCompositorEffect & = delete;
    MPLSCompositorEffect(MPLSCompositorEffect &&) = delete;
    auto operator=(MPLSCompositorEffect &&) -> MPLSCompositorEffect & = delete;

    gs_effect_t *const effect;
    gs_eparam_t *const epImage;
    gs_eparam_t *const epBlurred;
    gs_eparam_t *const epMask;
    gs_eparam_t *const epProbability;
    gs_eparam_t *const epThreshold;
    gs_eparam_t *const epMaskWidth;
    gs_eparam_t *const epMaskHeight;
    gs_eparam_t *const epHalfPixel;
    gs_eparam_t *const epStrength;
    gs_eparam_t *const epFocusPoint;
    gs_eparam_t *const epLevelOffset;
    gs_eparam_t *const epLevelScale;
    gs_eparam_t *const epGuide;
    gs_eparam_t *const epEps;
    gs_eparam_t *const epBoxRadius;
};

/// The effect MPLSCompositor draws with, compiled on the first call inside the graphics context and
/// shared by every compositor; libobs keeps it until the graphics subsystem is destroyed.
/// @throws std::runtime_error with the compiler's messages when the effect cannot be created.
/// @throws MPLSCompositorEffectError when it lacks a technique or a parameter.
const MPLSCompositorEffect &makeMPLSCompositorEffect();

/// The passes of MPLSCompositor on the shared effect of makeMPLSCompositorEffect(). The draws use the current render
/// target, projection and blend state of the caller.
///
/// Construct, run and destroy instances only inside the OBS graphics context.
class MPLSCompositorOpsEffect final : public MPLSCompositorOps
{
  public:
    /// A texture as an image: owned when the backend created it, borrowed when it wraps one of the caller.
    struct EffectImage final : Image
    {
        struct TextureDeleter
        {
            void operator()(gs_texture_t *texture) const noexcept
            {
                gs_texture_destroy(texture);
            }
        };

        gs_texture_t *texture = nullptr;
        std::unique_ptr<gs_texture_t, TextureDeleter> owned;
    };

    /// An image of a texture the caller owns and keeps alive while the image is used, such as the frame or the
    /// probability.
    static auto wrap(gs_texture_t *texture) noexcept -> EffectImage;

    /// The texture of an image of this backend.
    static auto textureOf(const Image &image) noexcept -> gs_texture_t *;

    /// @throws std::runtime_error when the effect cannot be created.
    /// @throws MPLSCompositorEffectError when it lacks a technique or a parameter.
    MPLSCompositorOpsEffect();

    auto createImage(std::uint32_t width, std::uint32_t height, Format format) -> std::unique_ptr<Image> override;
    void run(const RefineMaskOp &op) noexcept override;
    void run(const CopyMaskOp &op) noexcept override;
    void run(const GuideOp &op) noexcept override;
    void run(const BoxFilterOp &op) noexcept override;
    void run(const GuidedCoefficientsOp &op) noexcept override;
    void run(const GuidedFinalizeOp &op) noexcept override;
    void run(const DownsampleOp &op) noexcept override;
    void run(const UpsampleOp &op) noexcept override;
    void run(const RemoveBackgroundOp &op) noexcept override;
    void run(const DrawFrameOp &op) noexcept override;
    void run(const DrawBlurredOp &op) noexcept override;

  private:
    const MPLSCompositorEffect &effect_;
};

} // namespace BackgroundRemoval
