// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "FilterContext.hpp"

#include <array>
#include <compare>
#include <exception>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include <obs-module.h>

#include <BackgroundRemoval/BackgroundImage/BackgroundImagePipeline.hpp>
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
    obs_data_set_default_bool(settings, kBlurBgKey, false);
    obs_data_set_default_double(settings, kBlurBgFactorKey, 4.0);
    obs_data_set_default_int(settings, kBlurBgFocusRatioKey, -100);
    obs_data_set_default_string(settings, kBackgroundImagePathKey, "");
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

    // Switching between Auto and the pipeline it selects recreates the pipeline too.
    if (selectedPipelineId() != previousPipelineId || (pipeline_ && !pipeline_->update()))
    {
        willRecreatePipelineOnNextTick_ = true;
    }
}

void FilterContext::videoTick() noexcept
{
    if (source_ == nullptr || isCrashed_ || !willRecreatePipelineOnNextTick_ || targetWidth_ == 0 || targetHeight_ == 0)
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
        return std::make_unique<MPLSPipeline>(settings_.get(), source_, targetWidth_, targetHeight_);
    case PipelineIds::kBackgroundImage:
        obs_log(LOG_INFO, "Creating the background image pipeline (%ux%u)", targetWidth_, targetHeight_);
        return std::make_unique<BackgroundImagePipeline>(settings_.get(), targetWidth_, targetHeight_);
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

// Writes the version notice into buf and returns it. The text comes only from string literals and the compiled-in
// locale, so nothing is escaped (SP-00014). A notice that does not fit is replaced with the plugin name, so that no tag
// or character is cut.
const char *versionNotice(const std::span<char> buf) noexcept
{
    // The status is left out while the versions are unordered, as before the latest version is fetched (SP-00019).
    const auto cmp = PluginGlobal::currentVersion() <=> PluginGlobal::latestRemoteVersion();
    const char *const status = cmp < 0 ? tr(tNewVersionAvailable{}) : cmp >= 0 ? tr(tUpToDate{}) : nullptr;

    std::span<char> rest = buf;
    bool fits = true;
    auto append = [&rest, &fits](const std::string_view sv) noexcept {
        // One byte is kept for the terminating null character.
        if (!fits || sv.size() >= rest.size())
        {
            fits = false;
            return;
        }
        std::char_traits<char>::copy(rest.data(), sv.data(), sv.size());
        rest = rest.subspan(sv.size());
    };

    append("<a href=\"https://github.com/royshil/obs-backgroundremoval/releases\">");
    append(tr(tBackgroundRemoval{}));
    append(" " PLUGIN_VERSION);
    if (status)
    {
        append(" (");
        append(status);
        append(")");
    }
    append("</a>");

    if (!fits)
    {
        return tr(tBackgroundRemoval{});
    }
    rest[0] = '\0';
    return buf.data();
}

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

    std::array<char, 1024> versionNoticeBuf;
    obs_properties_add_text(p, "v2_VersionNotice", versionNotice(versionNoticeBuf), OBS_TEXT_INFO);

    // MARK: - General Properties

    obs_properties_t *const pGeneral = obs_properties_create();
    obs_properties_add_group(p, "v2_GeneralGroup", tr(tGeneral{}), OBS_GROUP_NORMAL, pGeneral);

    obs_property_t *const pipeline =
        obs_properties_add_list(pGeneral, kPipelineIdKey, tr(tPipeline{}), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(pipeline, tr(tAuto{}), PipelineIds::kAuto);
    obs_property_list_add_int(pipeline, tr(tMediaPipeLandscapeDefaultGPU{}), PipelineIds::kMPLS);
    obs_property_list_add_int(pipeline, tr(tBackgroundImageOnly{}), PipelineIds::kBackgroundImage);
    obs_property_set_long_description(pipeline, tr(tPipelineDescription{}));

    obs_property_t *const backgroundImage =
        obs_properties_add_path(pGeneral, kBackgroundImagePathKey, tr(tBackgroundImage{}), OBS_PATH_FILE,
                                tr(tBackgroundImageFilter{}), nullptr);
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

void videoTick(void *data, float) noexcept
{
    if (data == nullptr)
        return;

    if (const auto ctx = *static_cast<std::shared_ptr<FilterContext> *>(data); ctx)
    {
        ctx->videoTick();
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
