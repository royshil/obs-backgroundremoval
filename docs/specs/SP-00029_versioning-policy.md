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
   filters for stable tags such as `2.2.0` and release candidate tags such as `2.2.1-rc.0`.
   The workflow filters tags by shape and does not compare the tag's numeric core with the
   CMake project version. Follow SemVer when choosing the numeric components, including its
   rule against leading zeros. Other prerelease suffixes, build metadata, and a leading `v`
   are outside the release tag format.
3. GitHub drafts for release candidate tags are marked as prereleases. Tagged builds use the
   numeric core as their plugin and Windows MSI version.
4. Add `-rc.N` only to a version with an odd patch number. For example, `2.2.1-rc.0`, `2.2.1-rc.1`
   and `2.2.1-rc.2` are valid, and `2.2.2-rc.0` is not. The tag filters do not check this.
5. Before publishing a draft release, verify that the tag's numeric core matches the CMake
   project version at that tag.

[SP-00028](SP-00028_package-release-ordering.md) specifies DEB and RPM package ordering.
[SP-01021](SP-01021_pg-semver.feature) specifies how the plugin parses and compares SemVer versions.
