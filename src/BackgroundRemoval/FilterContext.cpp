// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "FilterContext.hpp"

#include <compare>
#include <exception>
#include <new>

#include <obs-module.h>

#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSOpsEffect.hpp>
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSPipeline.hpp>
#include <BackgroundRemoval/NullPipeline.hpp>
#include <PluginGlobal/PluginVersion.hpp>
#include <PluginLocale/PluginLocale.hpp>
#include <UI/AboutDialogIntegration.hpp>
#include <plugin-support.h>

using namespace PluginLocale;

namespace BackgroundRemoval
{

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

void FilterContext::update(obs_data_t *settings) noexcept
try
{
    obs_data_clear(settings_.get());
    obs_data_apply(settings_.get(), settings);

    // The image is loaded only while the background is replaced (SP-00010).
    const bool drawsImage = obs_data_get_bool(settings_.get(), kReplaceBgKey);
    const char *const imagePath = obs_data_get_string(settings_.get(), kBgImagePathKey);
    backgroundImage_.setPath(drawsImage && imagePath ? imagePath : "");
    if (drawsImage && (!imagePath || imagePath[0] == '\0'))
    {
        obs_log_warning("The background image could not be loaded: no image is chosen");
    }

    if (lifecycle_.update(settings_.get()) || (pipeline_ && !pipeline_->update()) ||
        settingsState_ == SettingsState::Failed)
    {
        lifecycle_.request();
        // The old pipeline may still hold settings that expose the background.
        settingsState_ = SettingsState::AwaitingRecreation;
    }
}
catch (const std::bad_alloc &)
{
    settingsState_ = SettingsState::Failed;
}
catch (const std::exception &exception)
{
    settingsState_ = SettingsState::Failed;
    obs_log_error("Failed to update the filter settings: %s", exception.what());
}
catch (...)
{
    settingsState_ = SettingsState::Failed;
    obs_log_error("Failed to update the filter settings: Unknown error");
}

auto FilterContext::missingRequiredImage() const noexcept -> bool
{
    return pipelineKindOf(lifecycle_.pipelineId()) == PipelineKind::MPLS &&
           obs_data_get_bool(settings_.get(), kReplaceBgKey) && !backgroundImage_.texture();
}

void FilterContext::videoTick(float seconds) noexcept
{
    if (source_ == nullptr || settingsState_ == SettingsState::Failed)
        return;

    backgroundImage_.tick(seconds);

    const bool imageMissing = missingRequiredImage();
    if (pipelineCrashedForMissingImage_ && !imageMissing)
    {
        lifecycle_.request();
    }

    // Starts the frame before any return below, and even while the parent is not showing: the parent
    // may become shown in its own video_tick after this one and be rendered in this frame, which must
    // then not draw a frame from before it was hidden. A pipeline created below starts with its frame
    // requested (SP-00002).
    if (pipeline_)
    {
        pipelineCrashedForMissingImage_ |= imageMissing;
        if (!pipelineCrashedForMissingImage_ && settingsState_ == SettingsState::Ready)
        {
            pipeline_->videoTick(seconds);
        }
    }

    obs_source_t *const parent = obs_filter_get_parent(source_);
    if (!lifecycle_.takeRequest(parent != nullptr && obs_source_showing(parent)))
        return;

    obs_enter_graphics();
    pipeline_.reset();
    pipeline_ = createPipeline();
    if (!pipeline_ && pipelineKindOf(lifecycle_.pipelineId()) != PipelineKind::Unknown)
    {
        lifecycle_.fail();
    }
    pipelineCrashedForMissingImage_ = pipeline_ && imageMissing;
    if (pipeline_)
    {
        settingsState_ = SettingsState::Ready;
    }
    obs_leave_graphics();
}

void FilterContext::videoRender() noexcept
{
    if (source_ == nullptr || settingsState_ == SettingsState::Failed)
        return;

    // Draws nothing while the parent is not showing, and creates no pipeline for it (SP-00031,
    // SP-00002).
    obs_source_t *const parent = obs_filter_get_parent(source_);
    if (parent == nullptr || !obs_source_showing(parent))
        return;

    if (pipeline_ && settingsState_ == SettingsState::Ready)
    {
        // A path change can discard the texture after tick. Record the crash here so the
        // next tick can request recreation even if it immediately loads the new image.
        pipelineCrashedForMissingImage_ |= missingRequiredImage();
        if (!pipelineCrashedForMissingImage_)
        {
            pipeline_->videoRender();
        }
    }

    if (obs_source_t *const target = obs_filter_get_target(source_); target != nullptr)
    {
        lifecycle_.setTargetSize(obs_source_get_base_width(target), obs_source_get_base_height(target));
    }
}

auto FilterContext::createPipeline() noexcept -> std::unique_ptr<IRenderingPipeline>
try
{
    const std::uint32_t width = lifecycle_.targetWidth();
    const std::uint32_t height = lifecycle_.targetHeight();
    switch (pipelineKindOf(lifecycle_.pipelineId()))
    {
    case PipelineKind::MPLS:
        obs_log(LOG_INFO, "Creating the MediaPipe (Landscape) shader pipeline (%ux%u)", width, height);
        return std::make_unique<MPLSPipeline>(settings_.get(), backgroundImage_, source_, width, height);
    case PipelineKind::Null:
        obs_log(LOG_INFO, "Creating the null pipeline (%ux%u)", width, height);
        return std::make_unique<NullPipeline>();
    case PipelineKind::Unknown:
        break;
    }
    obs_log(LOG_ERROR, "Unknown rendering pipeline ID: %lld", static_cast<long long>(lifecycle_.pipelineId()));
    return nullptr;
}
catch (const std::bad_alloc &)
{
    return nullptr;
}
catch (const MPLSEffectError &error)
{
    obs_log_error("Failed to create the rendering pipeline: %s: %s", error.what(), error.detail());
    return nullptr;
}
catch (const MPLSLayerError &error)
{
    obs_log_error("Failed to create the rendering pipeline: %s: %s", error.what(), error.layerName());
    return nullptr;
}
catch (const std::exception &exception)
{
    obs_log_error("Failed to create the rendering pipeline: %s", exception.what());
    return nullptr;
}
catch (...)
{
    obs_log_error("Failed to create the rendering pipeline: Unknown error");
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
    return ctx.release();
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

// Only destroy() deletes the FilterContext, and no callback runs at the same time: libobs calls it
// once the last reference to the source is released, and holds a reference while it calls the other
// callbacks (SP-00026).
void destroy(void *data) noexcept
{
    delete static_cast<FilterContext *>(data);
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
    obs_property_list_add_int(pipeline, tr(tNone{}), PipelineIds::kNull);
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
    if (auto *const ctx = static_cast<FilterContext *>(data); ctx != nullptr)
    {
        ctx->update(settings);
    }
}

void videoTick(void *data, float seconds) noexcept
{
    if (auto *const ctx = static_cast<FilterContext *>(data); ctx != nullptr)
    {
        ctx->videoTick(seconds);
    }
}

void videoRender(void *data, gs_effect_t *) noexcept
{
    if (auto *const ctx = static_cast<FilterContext *>(data); ctx != nullptr)
    {
        ctx->videoRender();
    }
}

} // namespace BackgroundRemoval
