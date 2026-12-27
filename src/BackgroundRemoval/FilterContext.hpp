// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <obs.h>

#include <cstdint>
#include <memory>

#include <BackgroundRemoval/BackgroundImage/BackgroundImage.hpp>
#include <BackgroundRemoval/IRenderingPipeline.hpp>
#include <BackgroundRemoval/PipelineLifecycle.hpp>

namespace BackgroundRemoval
{

// MARK: - OBS callbacks of the Background Removal filter
//
// pluginloader_load() registers them with obs_register_source(). The filter has no get_width and
// get_height, so that libobs reports the size of the target (SP-00002).

const char *getName(void *) noexcept;
void *create(obs_data_t *settings, obs_source_t *source) noexcept;
void destroy(void *data) noexcept;
void getDefaults(obs_data_t *settings) noexcept;
obs_properties_t *getProperties(void *) noexcept;
void update(void *data, obs_data_t *settings) noexcept;
void videoTick(void *data, float seconds) noexcept;
void videoRender(void *data, gs_effect_t *effect) noexcept;

/// The context object of one Background Removal filter. create() gives it to libobs as the data of
/// the source, and destroy() deletes it. The other OBS callbacks call update(), videoTick() and
/// videoRender() on it. It and what it owns are never given to a thread that OBS Studio does not
/// manage (SP-00026).
class FilterContext final
{
  public:
    explicit FilterContext(obs_source_t *source) noexcept;

    ~FilterContext() noexcept;

    // No copying allowed
    FilterContext(const FilterContext &) = delete;
    FilterContext &operator=(const FilterContext &) = delete;

    // No moving allowed
    FilterContext(FilterContext &&) = delete;
    FilterContext &operator=(FilterContext &&) = delete;

    // libobs defers update() of a video source into its video tick, so update(), videoTick() and
    // videoRender() all run on the graphics thread. create() calls update() before libobs has the
    // context.

    void update(obs_data_t *settings) noexcept;
    void videoTick(float seconds) noexcept;
    void videoRender() noexcept;

  private:
    struct ObsDataDeleter
    {
        void operator()(obs_data_t *data) const noexcept
        {
            obs_data_release(data);
        }
    };

    /// Creates the pipeline that lifecycle_ selects, at its target size.
    /// Call it inside the graphics context.
    /// @return The pipeline, or null when the ID is unknown or creating it threw.
    auto createPipeline() noexcept -> std::unique_ptr<IRenderingPipeline>;

    [[nodiscard]] auto missingRequiredImage() const noexcept -> bool;

    obs_source_t *const source_;

    /// A copy of the settings that update() was last given, with the defaults. The settings of the
    /// source itself are changed by obs_source_update() on any thread without a lock. The pipeline
    /// borrows this object, which is never replaced.
    const std::unique_ptr<obs_data_t, ObsDataDeleter> settings_{obs_data_create()};

    /// Decides when pipeline_ is recreated. Its target size is the one that the last videoRender() saw while
    /// the parent was showing.
    PipelineLifecycle lifecycle_;

    /// The image of v2_BgImagePath while something draws it, which the pipelines borrow.
    BackgroundImage backgroundImage_;

    /// The current pipeline cannot draw again without being replaced (SP-00002, SP-00010).
    bool pipelineCrashedForMissingImage_ = false;
    enum class SettingsState
    {
        Ready,
        Failed,
        AwaitingRecreation,
    };
    SettingsState settingsState_ = SettingsState::Ready;

    /// Declared after settings_ and backgroundImage_, so that it is destroyed first.
    std::unique_ptr<IRenderingPipeline> pipeline_;
};

inline obs_source_info getSourceInfo() noexcept
{
    obs_source_info br{};
    br.id = "background_removal";
    br.type = OBS_SOURCE_TYPE_FILTER;
    br.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_SRGB;
    br.get_name = BackgroundRemoval::getName;
    br.create = BackgroundRemoval::create;
    br.destroy = BackgroundRemoval::destroy;
    br.get_defaults = BackgroundRemoval::getDefaults;
    br.get_properties = BackgroundRemoval::getProperties;
    br.update = BackgroundRemoval::update;
    br.video_tick = BackgroundRemoval::videoTick;
    br.video_render = BackgroundRemoval::videoRender;
    return br;
}

} // namespace BackgroundRemoval
