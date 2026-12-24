// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <obs.h>

#include <cstdint>
#include <memory>

#include <BackgroundRemoval/BackgroundImage/BackgroundImage.hpp>
#include <BackgroundRemoval/IRenderingPipeline.hpp>

namespace BackgroundRemoval
{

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

    /// The v2_PipelineId setting, as it is: Auto is not resolved.
    auto selectedPipelineId() const noexcept -> std::int64_t;

    /// Creates the pipeline that selectedPipelineId() selects, at targetWidth_ x targetHeight_.
    /// Call it inside the graphics context.
    /// @return The pipeline, or null when the ID is unknown or creating it threw.
    auto createPipeline() noexcept -> std::unique_ptr<IRenderingPipeline>;

    obs_source_t *const source_;

    /// A copy of the settings that update() was last given, with the defaults. The settings of the
    /// source itself are changed by obs_source_update() on any thread without a lock. The pipeline
    /// borrows this object, which is never replaced.
    const std::unique_ptr<obs_data_t, ObsDataDeleter> settings_{obs_data_create()};

    /// The base size of the target, seen by the last videoRender() while the parent was showing;
    /// 0 until then. The pipeline is created at this size.
    std::uint32_t targetWidth_ = 0;
    std::uint32_t targetHeight_ = 0;

    /// Set when pipeline_ no longer matches the pipeline selection, the target's size or the
    /// settings; the next videoTick() creates the pipeline anew and clears it. A creation that
    /// fails clears it too, so that it is not tried again until one of them changes (SP-00002).
    bool willRecreatePipelineOnNextTick_ = true;

    /// The image of v2_BgImagePath while something draws it, which the pipelines borrow.
    BackgroundImage backgroundImage_;

    /// Declared after settings_ and backgroundImage_, so that it is destroyed first.
    std::unique_ptr<IRenderingPipeline> pipeline_;

    /// Set when creating a pipeline threw, a failure that cannot be recovered from: the filter
    /// creates no pipeline again and draws nothing. The handler of std::bad_alloc only sets it
    /// (SP-00020). Only member functions set it, never an OBS callback through the pointer to the object.
    bool isCrashed_ = false;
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
