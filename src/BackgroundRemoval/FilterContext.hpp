// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <obs.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include "PipelineFactory.hpp"

namespace BackgroundRemoval
{

class IRenderingPipeline;

class FilterContext final
{
  public:
    FilterContext(obs_data_t *settings, obs_source_t *source);
    ~FilterContext() noexcept;

    // No copying allowed
    FilterContext(const FilterContext &) = delete;
    FilterContext &operator=(const FilterContext &) = delete;

    // No moving allowed
    FilterContext(FilterContext &&) = delete;
    FilterContext &operator=(FilterContext &&) = delete;

    static const char *getName(void *) noexcept;
    static void *create(obs_data_t *settings, obs_source_t *source) noexcept;
    static void destroy(void *data) noexcept;
    static void getDefaults(obs_data_t *settings) noexcept;
    static obs_properties_t *getProperties(void *data) noexcept;
    static void update(void *data, obs_data_t *settings) noexcept;
    static std::uint32_t getWidth(void *data) noexcept;
    static std::uint32_t getHeight(void *data) noexcept;
    static void videoTick(void *data, float seconds) noexcept;
    static void videoRender(void *data, gs_effect_t *effect) noexcept;

    // Assigned member by member: GCC warns about the members a designated initializer leaves out.
    constexpr static const obs_source_info kSourceInfo = [] {
        obs_source_info info{};
        info.id = "background_removal";
        info.type = OBS_SOURCE_TYPE_FILTER;
        info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_SRGB;
        info.get_name = getName;
        info.create = create;
        info.destroy = destroy;
        info.get_width = getWidth;
        info.get_height = getHeight;
        info.get_defaults = getDefaults;
        info.get_properties = getProperties;
        info.update = update;
        info.video_tick = videoTick;
        info.video_render = videoRender;
        return info;
    }();

  private:
    /// What a pipeline is created for; any change recreates it.
    struct PipelineKey
    {
        std::int64_t pipelineId = 0;
        std::uint32_t sourceWidth = 0;
        std::uint32_t sourceHeight = 0;
        /// The image of the background image pipeline, empty for the other pipelines.
        std::string backgroundImagePath;
        auto operator==(const PipelineKey &) const -> bool = default;
    };

    void readSettings(obs_data_t *settings) noexcept;
    void applySettings(IRenderingPipeline &pipeline) const noexcept;
    void tick() noexcept;
    void resetPipeline() noexcept;
    void render() noexcept;

    obs_source_t *const source_;

    // Written by update() on the UI thread, read on the graphics thread and by getWidth() and
    // getHeight() on any thread.
    std::atomic<std::int64_t> pipelineId_{0};
    // Written by video_tick on the graphics thread, read by getWidth() and getHeight() on any thread:
    // the output size of pipeline_, or 0 without one.
    std::atomic<std::uint32_t> outputWidth_{0};
    std::atomic<std::uint32_t> outputHeight_{0};
    std::atomic<bool> blurBgEnabled_{false};
    std::atomic<double> blurBgStrength_{4.0};
    std::atomic<double> blurBgFocusRatio_{-100.0};
    // Written by update() on the UI thread, read on the graphics thread.
    mutable std::mutex backgroundImagePathMutex_;
    std::string backgroundImagePath_;

    // Graphics thread only: video_tick and video_render both run there.
    std::unique_ptr<IRenderingPipeline> pipeline_;
    /// What pipeline_ was created for, or failed to be created for.
    std::optional<PipelineKey> pipelineKey_;

    static std::string getVersionNotice();
    static bool handleAboutButtonClicked(obs_properties_t *, obs_property_t *, void *);
};

} // namespace BackgroundRemoval
