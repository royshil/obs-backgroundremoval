// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <doctest.h>

#include <memory>
#include <string>

#include <BackgroundRemoval/FilterContext.hpp>

using Properties = std::unique_ptr<obs_properties_t, decltype(&obs_properties_destroy)>;

TEST_CASE("SP-01027.1 The properties hold the image in the Replace Background group")
{
    const Properties properties(BackgroundRemoval::getProperties(nullptr), obs_properties_destroy);
    REQUIRE(properties != nullptr);
    obs_property_t *const group = obs_properties_get(properties.get(), "v2_ReplaceBg");
    REQUIRE(group != nullptr);
    REQUIRE(obs_property_get_type(group) == OBS_PROPERTY_GROUP);
    CHECK(obs_property_group_type(group) == OBS_GROUP_CHECKABLE);
    obs_property_t *const path = obs_properties_get(obs_property_group_content(group), "v2_BgImagePath");
    REQUIRE(path != nullptr);
    CHECK(obs_property_get_type(path) == OBS_PROPERTY_PATH);
}

TEST_CASE("SP-01028.2 The Pipeline list holds None last")
{
    const Properties properties(BackgroundRemoval::getProperties(nullptr), obs_properties_destroy);
    REQUIRE(properties != nullptr);
    obs_property_t *const pipeline = obs_properties_get(properties.get(), "v2_PipelineId");
    REQUIRE(pipeline != nullptr);
    REQUIRE(obs_property_list_item_count(pipeline) == 3);
    CHECK(obs_property_list_item_int(pipeline, 0) == 0);
    CHECK(obs_property_list_item_int(pipeline, 1) == 5318912);
    CHECK(obs_property_list_item_int(pipeline, 2) == 5325824);
    CHECK(std::string(obs_property_list_item_name(pipeline, 2)) == "None");
}

TEST_CASE("SP-01033.1 The source info has every callback of the filter")
{
    const obs_source_info info = BackgroundRemoval::getSourceInfo();
    CHECK(info.id != nullptr);
    CHECK(info.get_name != nullptr);
    CHECK(info.create != nullptr);
    CHECK(info.destroy != nullptr);
    CHECK(info.get_defaults != nullptr);
    CHECK(info.get_properties != nullptr);
    CHECK(info.update != nullptr);
    CHECK(info.video_tick != nullptr);
    CHECK(info.video_render != nullptr);
}
