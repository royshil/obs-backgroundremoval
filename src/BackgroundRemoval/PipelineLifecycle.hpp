// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>

#include <obs.h>

namespace BackgroundRemoval
{

/// The selected pipeline: a value of PipelineIds (SP-00011).
inline constexpr const char *kPipelineIdKey = "v2_PipelineId";

/// The values of the v2_PipelineId setting. They are assigned by date and never change (SP-00008).
namespace PipelineIds
{

/// Selects the recommended pipeline.
constexpr std::int64_t kAuto = 0;

/// MediaPipe Selfie Segmenter (landscape) on OBS pixel shaders; see MPLSPipeline. 2026-11-20, 0.
constexpr std::int64_t kMPLS = 5318912;

/// Draws nothing; see NullPipeline (SP-00025). 2026-12-17, 0.
constexpr std::int64_t kNull = 5325824;

} // namespace PipelineIds

/// The pipelines that a selection creates.
enum class PipelineKind
{
    /// The selection is unknown to this build, and nothing is created.
    Unknown,
    MPLS,
    Null,
};

/// The pipeline that an ID selects.
[[nodiscard]] constexpr auto pipelineKindOf(std::int64_t pipelineId) noexcept -> PipelineKind
{
    switch (pipelineId)
    {
    case PipelineIds::kAuto:
    case PipelineIds::kMPLS:
        return PipelineKind::MPLS;
    case PipelineIds::kNull:
        return PipelineKind::Null;
    default:
        return PipelineKind::Unknown;
    }
}

/// Decides when a filter recreates its pipeline (SP-00002). It creates none itself and needs neither
/// the OBS core nor a graphics context.
class PipelineLifecycle final
{
  public:
    /// Takes the selection from the settings of the filter, and requests the pipeline anew when it changed.
    /// Switching between Auto and the pipeline it selects is a change too.
    /// @return Whether the selection changed.
    auto update(obs_data_t *settings) noexcept -> bool
    {
        const std::int64_t pipelineId = obs_data_get_int(settings, kPipelineIdKey);
        if (pipelineId == pipelineId_)
        {
            return false;
        }
        pipelineId_ = pipelineId;
        requested_ = true;
        return true;
    }

    /// Takes the base size of the target, and requests the pipeline anew when it changed.
    void setTargetSize(std::uint32_t width, std::uint32_t height) noexcept
    {
        if (width != targetWidth_ || height != targetHeight_)
        {
            targetWidth_ = width;
            targetHeight_ = height;
            requested_ = true;
        }
    }

    /// Requests the pipeline anew when it cannot follow the settings.
    void request() noexcept
    {
        requested_ = true;
    }

    /// Whether to recreate the pipeline now, which clears the request: a creation that yields no pipeline
    /// is not tried again until something changes. The request is kept while the parent is not showing or
    /// the size of the target is not known.
    [[nodiscard]] auto takeRequest(bool parentShowing) noexcept -> bool
    {
        if (failed_ || !requested_ || !parentShowing || targetWidth_ == 0 || targetHeight_ == 0)
        {
            return false;
        }
        requested_ = false;
        return true;
    }

    /// Records that creating a pipeline threw, a failure that cannot be recovered from: no pipeline is
    /// created again.
    void fail() noexcept
    {
        failed_ = true;
    }

    /// The v2_PipelineId setting, as it is: Auto is not resolved.
    [[nodiscard]] auto pipelineId() const noexcept -> std::int64_t
    {
        return pipelineId_;
    }

    [[nodiscard]] auto targetWidth() const noexcept -> std::uint32_t
    {
        return targetWidth_;
    }

    [[nodiscard]] auto targetHeight() const noexcept -> std::uint32_t
    {
        return targetHeight_;
    }

  private:
    std::int64_t pipelineId_ = PipelineIds::kAuto;
    /// 0 until setTargetSize() is called.
    std::uint32_t targetWidth_ = 0;
    std::uint32_t targetHeight_ = 0;
    bool requested_ = true;
    bool failed_ = false;
};

} // namespace BackgroundRemoval
