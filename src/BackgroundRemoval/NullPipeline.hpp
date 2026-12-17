// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <BackgroundRemoval/IRenderingPipeline.hpp>

namespace BackgroundRemoval
{

/// Draws nothing of the source, whatever the settings: the pipeline "None" (SP-00025).
class NullPipeline final : public IRenderingPipeline
{
  public:
    NullPipeline() noexcept = default;
    ~NullPipeline() noexcept override = default;

    NullPipeline(const NullPipeline &) = delete;
    auto operator=(const NullPipeline &) -> NullPipeline & = delete;
    NullPipeline(NullPipeline &&) = delete;
    auto operator=(NullPipeline &&) -> NullPipeline & = delete;

    [[nodiscard]] auto update() noexcept -> bool override
    {
        return true;
    }

    void videoTick(float) noexcept override
    {
    }

    void videoRender() noexcept override
    {
    }
};

} // namespace BackgroundRemoval
