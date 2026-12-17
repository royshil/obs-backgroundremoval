// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "FilterContext.hpp"

#include <compare>
#include <exception>
#include <new>
#include <utility>

#include <obs-module.h>

#include <BackgroundRemoval/BackgroundImage/BackgroundImagePipeline.hpp>
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSOpsEffect.hpp>
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSPipeline.hpp>
#include <PluginGlobal/PluginVersion.hpp>
#include <PluginLocale/PluginLocale.hpp>
#include <UI/AboutDialogIntegration.hpp>
#include <plugin-support.h>

using namespace PluginLocale;

namespace BackgroundRemoval
{

namespace
{

/// The selected pipeline: a value of PipelineIds (SP-00011).
constexpr const char *kPipelineIdKey = "v2_PipelineId";

} // namespace

void getDefaults(obs_data_t *settings) noexcept
{
    obs_data_set_default_int(settings, kPipelineIdKey, PipelineIds::kAuto);
    obs_data_set_default_bool(settings, kRefineMaskEnabledKey, true);
    obs_data_set_default_int(settings, kMaskRefinementMethodKey, kMaskRefinementAverage);
    obs_data_set_default_double(settings, kMaskThresholdKey, 0.5);
    obs_data_set_default_bool(settings, kBlurBgKey, false);
    obs_data_set_default_double(settings, kBlurBgFactorKey, 4.0);
    obs_data_set_default_int(settings, kBlurBgFocusRatioKey, -100);
    obs_data_set_default_bool(settings, kReplaceBgKey, false);
    obs_data_set_default_string(settings, kBgImagePathKey, "");
    obs_data_set_default_double(settings, kLoadBudgetKey, MPLSPipeline::kDefaultLoadBudget);
}

// MARK: - FilterContext

FilterContext::FilterContext(obs_source_t *source) noexcept : source_{source}
{
    getDefaults(settings_.get());
}

FilterContext::~FilterContext() noexcept
{
    // destroy() can be called on any thread, and a pipeline is destroyed inside the graphics
    // context.
    if (pipeline_)
    {
        obs_enter_graphics();
        pipeline_.reset();
        obs_leave_graphics();
    }
}

auto FilterContext::selectedPipelineId() const noexcept -> std::int64_t
{
    return obs_data_get_int(settings_.get(), kPipelineIdKey);
}

void FilterContext::update(obs_data_t *settings) noexcept
{
    const std::int64_t previousPipelineId = selectedPipelineId();

    obs_data_clear(settings_.get());
    obs_data_apply(settings_.get(), settings);

    // The image is loaded only while something draws it: the replacement of the background, or the background image
    // pipeline (SP-00010).
    const bool drawsImage =
        obs_data_get_bool(settings_.get(), kReplaceBgKey) || selectedPipelineId() == PipelineIds::kBackgroundImage;
    const char *const imagePath = obs_data_get_string(settings_.get(), kBgImagePathKey);
    backgroundImage_.setPath(drawsImage && imagePath ? imagePath : "");
    if (drawsImage && (!imagePath || imagePath[0] == '\0'))
    {
        obs_log_warning("The background image could not be loaded: no image is chosen");
    }

    // Switching between Auto and the pipeline it selects recreates the pipeline too.
    if (selectedPipelineId() != previousPipelineId || (pipeline_ && !pipeline_->update()))
    {
        willRecreatePipelineOnNextTick_ = true;
    }
}

void FilterContext::videoTick(float seconds) noexcept
{
    if (source_ == nullptr)
        return;

    backgroundImage_.tick(seconds);

    // Starts the frame before any return below, and even while the parent is not showing: the parent
    // may become shown in its own video_tick after this one and be rendered in this frame, which must
    // then not draw a frame from before it was hidden. A pipeline created below starts with its frame
    // requested (SP-00002).
    if (pipeline_)
    {
        pipeline_->videoTick(seconds);
    }

    if (isCrashed_ || !willRecreatePipelineOnNextTick_ || targetWidth_ == 0 || targetHeight_ == 0)
        return;

    // Creates no pipeline while the parent is not showing, and keeps the flag for when it is (SP-00002).
    obs_source_t *const parent = obs_filter_get_parent(source_);
    if (parent == nullptr || !obs_source_showing(parent))
        return;

    willRecreatePipelineOnNextTick_ = false;

    obs_enter_graphics();
    pipeline_.reset();
    pipeline_ = createPipeline();
    obs_leave_graphics();
}

void FilterContext::videoRender() noexcept
{
    if (source_ == nullptr)
        return;

    // Draws nothing while the parent is not showing, and creates no pipeline for it (SP-00001,
    // SP-00002).
    obs_source_t *const parent = obs_filter_get_parent(source_);
    if (parent == nullptr || !obs_source_showing(parent))
        return;

    if (pipeline_)
    {
        pipeline_->videoRender();
    }

    if (obs_source_t *const target = obs_filter_get_target(source_); target != nullptr)
    {
        const std::uint32_t width = obs_source_get_base_width(target);
        const std::uint32_t height = obs_source_get_base_height(target);
        if (width != targetWidth_ || height != targetHeight_)
        {
            targetWidth_ = width;
            targetHeight_ = height;
            willRecreatePipelineOnNextTick_ = true;
        }
    }
}

auto FilterContext::createPipeline() noexcept -> std::unique_ptr<IRenderingPipeline>
try
{
    const std::int64_t pipelineId = selectedPipelineId();
    switch (pipelineId)
    {
    case PipelineIds::kAuto:
    case PipelineIds::kMPLS:
        obs_log(LOG_INFO, "Creating the MediaPipe (Landscape) shader pipeline (%ux%u)", targetWidth_, targetHeight_);
        return std::make_unique<MPLSPipeline>(settings_.get(), backgroundImage_, source_, targetWidth_, targetHeight_);
    case PipelineIds::kBackgroundImage:
        obs_log(LOG_INFO, "Creating the background image pipeline (%ux%u)", targetWidth_, targetHeight_);
        return std::make_unique<BackgroundImagePipeline>(backgroundImage_, source_, targetWidth_, targetHeight_);
    default:
        obs_log(LOG_ERROR, "Unknown rendering pipeline ID: %lld", static_cast<long long>(pipelineId));
        return nullptr;
    }
}
catch (const std::bad_alloc &)
{
    isCrashed_ = true;
    return nullptr;
}
catch (const MPLSEffectError &error)
{
    obs_log_error("Failed to create the rendering pipeline: %s: %s", error.what(), error.name());
    isCrashed_ = true;
    return nullptr;
}
catch (const MPLSLayerError &error)
{
    obs_log_error("Failed to create the rendering pipeline: %s: %s", error.what(), error.layerName());
    isCrashed_ = true;
    return nullptr;
}
catch (const std::exception &exception)
{
    obs_log_error("Failed to create the rendering pipeline: %s", exception.what());
    isCrashed_ = true;
    return nullptr;
}
catch (...)
{
    obs_log_error("Failed to create the rendering pipeline: Unknown error");
    isCrashed_ = true;
    return nullptr;
}

// MARK: - OBS callbacks

const char *getName(void *) noexcept
{
    return tr(tBackgroundRemoval{});
}

void *create(obs_data_t *settings, obs_source_t *source) noexcept
try
{
    auto ctx = std::make_unique<FilterContext>(source);
    ctx->update(settings);
    return new std::shared_ptr<FilterContext>(std::move(ctx));
}
catch (const std::bad_alloc &)
{
    // You MUST NOT handle any error on bad_alloc
    return nullptr;
}
catch (const std::exception &exception)
{
    obs_log_error("Exception thrown on Background Removal filter creation: %s", exception.what());
    return nullptr;
}
catch (...)
{
    obs_log_error("Unknown Exception thrown on Background Removal filter creation");
    return nullptr;
}

void destroy(void *data) noexcept
{
    delete static_cast<std::shared_ptr<FilterContext> *>(data);
}

namespace
{

bool handleAboutButtonClicked(obs_properties_t *, obs_property_t *, void *) noexcept
try
{
    static_cast<void>(AboutDialogIntegration::show());
    return false;
}
catch (const std::bad_alloc &)
{
    return false;
}
catch (const std::exception &exception)
{
    obs_log(LOG_ERROR, "Failed to show the About dialog: %s", exception.what());
    return false;
}
catch (...)
{
    obs_log(LOG_ERROR, "Failed to show the About dialog: Unknown error");
    return false;
}

} // namespace

obs_properties_t *getProperties(void *) noexcept
{
    obs_properties_t *const p = obs_properties_create();

    // MARK: - Header

    // The status is left out while the versions are unordered, as before the latest version is fetched (SP-00019).
    const auto cmp = PluginGlobal::currentVersion() <=> PluginGlobal::latestRemoteVersion();
    const char *const versionNotice = cmp < 0    ? tr(tVersionNoticeNewVersion{})
                                      : cmp >= 0 ? tr(tVersionNoticeUpToDate{})
                                                 : tr(tVersionNotice{});
    obs_property_t *const versionNoticeProperty =
        obs_properties_add_text(p, "v2_VersionNotice", versionNotice, OBS_TEXT_INFO);
    // OBS Studio leaves extra space around a wrapped info label, and the notice fits on one line.
    obs_property_text_set_info_word_wrap(versionNoticeProperty, false);

    // MARK: - General Properties

    obs_properties_t *const pGeneral = obs_properties_create();
    obs_properties_add_group(p, "v2_GeneralGroup", tr(tGeneral{}), OBS_GROUP_NORMAL, pGeneral);

    obs_property_t *const pipeline =
        obs_properties_add_list(pGeneral, kPipelineIdKey, tr(tPipeline{}), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(pipeline, tr(tAuto{}), PipelineIds::kAuto);
    obs_property_list_add_int(pipeline, tr(tMediaPipeLandscapeDefaultGPU{}), PipelineIds::kMPLS);
    obs_property_list_add_int(pipeline, tr(tBackgroundImageOnly{}), PipelineIds::kBackgroundImage);
    obs_property_set_long_description(pipeline, tr(tPipelineDescription{}));

    obs_property_t *const loadBudget =
        obs_properties_add_float_slider(pGeneral, kLoadBudgetKey, tr(tLoadBudget{}), 0.0, 1.0, 0.05);
    obs_property_set_long_description(loadBudget, tr(tLoadBudgetDescription{}));

    // MARK: - Replace Background Properties

    obs_properties_t *const pReplace = obs_properties_create();
    obs_properties_add_group(p, kReplaceBgKey, tr(tReplaceBackground{}), OBS_GROUP_CHECKABLE, pReplace);

    obs_property_t *const backgroundImage = obs_properties_add_path(
        pReplace, kBgImagePathKey, tr(tBackgroundImage{}), OBS_PATH_FILE, tr(tBackgroundImageFilter{}), nullptr);
    obs_property_set_long_description(backgroundImage, tr(tBackgroundImageDescription{}));

    // MARK: - Blur Background Properties

    obs_properties_t *const blurProperties = obs_properties_create();
    obs_properties_add_group(p, kBlurBgKey, tr(tBlurBackground{}), OBS_GROUP_CHECKABLE, blurProperties);

    obs_property_t *const blurStrength =
        obs_properties_add_float_slider(blurProperties, kBlurBgFactorKey, tr(tStrength{}), 0.0, 20.0, 0.1);
    obs_property_set_long_description(blurStrength, tr(tStrengthDescription{}));
    obs_property_t *const blurFocusRatio =
        obs_properties_add_int_slider(blurProperties, kBlurBgFocusRatioKey, tr(tFocusRatio{}), -100, 100, 1);
    obs_property_int_set_suffix(blurFocusRatio, "%");
    obs_property_set_long_description(blurFocusRatio, tr(tFocusRatioDescription{}));

    // MARK: - Refine Mask Properties

    obs_properties_t *const pRefineMask = obs_properties_create();
    obs_properties_add_group(p, kRefineMaskEnabledKey, tr(tRefineMask{}), OBS_GROUP_CHECKABLE, pRefineMask);

    obs_property_t *const maskRefinement = obs_properties_add_list(pRefineMask, kMaskRefinementMethodKey, tr(tMethod{}),
                                                                   OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(maskRefinement, tr(tMaskRefinementAverage{}), kMaskRefinementAverage);
    obs_property_list_add_int(maskRefinement, tr(tMaskRefinementGuidedFilter{}), kMaskRefinementGuidedFilter);
    obs_property_set_long_description(maskRefinement, tr(tMaskRefinementDescription{}));

    obs_property_t *const maskThreshold =
        obs_properties_add_float_slider(pRefineMask, kMaskThresholdKey, tr(tMaskThreshold{}), 0.0, 1.0, 0.01);
    obs_property_set_long_description(maskThreshold, tr(tMaskThresholdDescription{}));

    // MARK: - Footer

    obs_properties_add_button2(p, "v2_AboutButton", tr(tAboutThisPlugin{}), handleAboutButtonClicked, nullptr);

    return p;
}

void update(void *data, obs_data_t *settings) noexcept
{
    if (data == nullptr)
        return;

    if (const auto ctx = *static_cast<std::shared_ptr<FilterContext> *>(data); ctx)
    {
        ctx->update(settings);
    }
}

void videoTick(void *data, float seconds) noexcept
{
    if (data == nullptr)
        return;

    if (const auto ctx = *static_cast<std::shared_ptr<FilterContext> *>(data); ctx)
    {
        ctx->videoTick(seconds);
    }
}

void videoRender(void *data, gs_effect_t *) noexcept
{
    if (data == nullptr)
        return;

    if (const auto ctx = *static_cast<std::shared_ptr<FilterContext> *>(data); ctx)
    {
        ctx->videoRender();
    }
}

} // namespace BackgroundRemoval
