---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00029: Versioning policy

## Principle

The CMake project version supplies the version for tagged builds and the numeric core for
release tags. Stable tags use `MAJOR.MINOR.PATCH`. Release candidate tags add `-rc.N`
to exercise the tagged release workflow.

## Requirements

1. Choose the next version core using [Semantic Versioning](https://semver.org/). Increment the
   major version for incompatible changes to the public interface, the minor version for
   backward-compatible features, and the patch version for backward-compatible fixes.
2. Use the CMake project version as the numeric core when creating a tag. The workflow uses tag
   filters for stable tags such as `2.0.0` and release candidate tags such as `2.0.0-rc.1`.
   The filters match the shape of the tag. Follow SemVer when choosing the numeric components,
   including its rule against leading zeros. Other prerelease suffixes, build metadata, and a
   leading `v` are outside the release tag format.
3. GitHub drafts for release candidate tags are marked as prereleases. Tagged builds use the
   numeric core as their plugin and Windows MSI version.
4. When moving from a release candidate to a stable release, increase the CMake project version
   and tag the new core without a suffix. For example, `2.0.0-rc.1` can be followed by `2.1.0`.
   Removing the suffix alone would leave the MSI with the same version, so Windows Installer
   would have no version increase to use for the upgrade.

[SP-00028](SP-00028_package-release-ordering.md) specifies DEB and RPM package ordering.
[SP-01021](SP-01021_pg-semver.feature) specifies how the plugin parses and compares SemVer versions.
