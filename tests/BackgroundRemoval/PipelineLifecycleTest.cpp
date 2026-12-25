// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

// SP-01035: which pipeline a selection creates and when, without the OBS core.

#include <doctest.h>

#include <memory>
#include <string>

#include <BackgroundRemoval/FilterContext.hpp>
#include <BackgroundRemoval/PipelineLifecycle.hpp>

using BackgroundRemoval::PipelineKind;
using BackgroundRemoval::pipelineKindOf;
using BackgroundRemoval::PipelineLifecycle;

namespace
{

/// Updates the lifecycle with the settings over the defaults of the filter.
void update(PipelineLifecycle &lifecycle, const std::string &settingsJson)
{
    const std::unique_ptr<obs_data_t, decltype(&obs_data_release)> settings(
        obs_data_create_from_json(settingsJson.c_str()), obs_data_release);
    REQUIRE(settings != nullptr);
    BackgroundRemoval::getDefaults(settings.get());
    lifecycle.update(settings.get());
}

/// A lifecycle whose first pipeline, for a target of 1280 x 720, has been requested and taken.
auto createdLifecycle() -> PipelineLifecycle
{
    PipelineLifecycle lifecycle;
    update(lifecycle, "{}");
    lifecycle.setTargetSize(1280, 720);
    REQUIRE(lifecycle.takeRequest(true));
    REQUIRE_FALSE(lifecycle.takeRequest(true));
    return lifecycle;
}

} // namespace

// MARK: SP-01035 Pipeline selection and recreation

TEST_CASE("SP-01035.1 An ID selects its pipeline")
{
    CHECK(pipelineKindOf(0) == PipelineKind::MPLS);
    CHECK(pipelineKindOf(5318912) == PipelineKind::MPLS);
    CHECK(pipelineKindOf(5325824) == PipelineKind::Null);
    CHECK(pipelineKindOf(5321216) == PipelineKind::Unknown);
    CHECK(pipelineKindOf(9999) == PipelineKind::Unknown);
}

TEST_CASE("SP-01035.2 Each change of the selection recreates the pipeline once")
{
    PipelineLifecycle lifecycle = createdLifecycle();
    for (int change = 1; change <= 10; ++change)
    {
        CAPTURE(change);
        update(lifecycle, change % 2 == 1 ? R"({"v2_PipelineId": 5318912})" : R"({"v2_PipelineId": 0})");
        CHECK(lifecycle.takeRequest(true));
        CHECK_FALSE(lifecycle.takeRequest(true));
    }
}

TEST_CASE("SP-01035.3 The replacement and the image never recreate the pipeline")
{
    PipelineLifecycle lifecycle = createdLifecycle();
    for (const std::string settings : {R"({"v2_ReplaceBg": true, "v2_BgImagePath": "first.png"})",
                                       R"({"v2_ReplaceBg": true, "v2_BgImagePath": "second.png"})",
                                       R"({"v2_ReplaceBg": false, "v2_BgImagePath": "second.png"})"})
    {
        CAPTURE(settings);
        update(lifecycle, settings);
        CHECK_FALSE(lifecycle.takeRequest(true));
    }
}

TEST_CASE("SP-01035.4 No pipeline is created again after a failure")
{
    PipelineLifecycle lifecycle = createdLifecycle();
    lifecycle.fail();
    lifecycle.setTargetSize(640, 360);
    CHECK_FALSE(lifecycle.takeRequest(true));
    update(lifecycle, R"({"v2_PipelineId": 5325824})");
    CHECK_FALSE(lifecycle.takeRequest(true));
    update(lifecycle, R"({"v2_PipelineId": 0})");
    CHECK_FALSE(lifecycle.takeRequest(true));
}
