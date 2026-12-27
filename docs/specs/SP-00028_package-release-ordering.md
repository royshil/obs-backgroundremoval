---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: Linux
---

# SP-00028: DEB and RPM package release ordering

## Principle

For the same package name, epoch, and upstream version, a local build with default settings can
upgrade to a GitHub pull request build, then to a merge queue build, then to a trunk build, then
to a GitHub tagged build, and finally to a distribution build with a revision in the range
specified below. An explicit local override of the package release is outside this guarantee.

## Requirements

| Build                        | Plugin SemVer suffix         | DEB revision and RPM release      |
| ---------------------------- | ---------------------------- | --------------------------------- |
| Local default                | None                         | `0~a0`                            |
| GitHub pull request          | `-alpha.pr.<run_number>`     | `0~gh0~alpha.pr.<run_number>`     |
| GitHub merge queue           | `-alpha.queued.<run_number>` | `0~gh0~alpha.queued.<run_number>` |
| GitHub trunk (`main` branch) | `-alpha.trunk.<run_number>`  | `0~gh0~alpha.trunk.<run_number>`  |
| GitHub tag                   | None                         | `0~gh1`                           |

The upstream version is the CMake project version. CI passes the complete revision to CPack.
The default local build reports the same plugin SemVer as the tag. Its DEB or RPM revision
places it below CI packages while source-based packagers can keep the plain upstream version.
Release candidates share their package revision with stable tags of the same upstream version.
The order among the packages of release candidates and a stable release of the same upstream
version is outside this guarantee.
Manual dispatch builds use `-alpha.dispatch` and `0~gh0~alpha.dispatch` for DEB and RPM.
Their ordering is outside this guarantee.
The pull request, merge queue and trunk workflow run numbers are positive decimal integers.
Each series uses the same prerelease identifiers in the plugin SemVer and package revision.
Within each series, a larger number must give a newer version. For the same upstream version
and epoch, every pull request build sorts before every merge queue build, and every merge queue
build sorts before every trunk build, regardless of their run numbers.

For Ubuntu, the distribution boundary covers revisions of the form `0ubuntuN` for decimal
integers `N >= 1`. For Fedora it covers releases of the form `N.fcM` for decimal integers
`N, M >= 1`. These are version comparisons for the same upstream version and epoch.

## Why the ordering holds

[Debian Policy][deb] compares alternating non-digit and digit runs. Its non-digit comparison
places `~` before letters. The [RPM comparison rules][rpm] split alphabetic and numeric segments
and also place `~` before an ordinary segment. Both compare letters lexically and numbers as
integers. [SemVer][semver] compares the prerelease identifiers from left to right and orders a
prerelease before its corresponding normal version.

| Required comparison                              | First deciding comparison                                                                                |
| ------------------------------------------------ | -------------------------------------------------------------------------------------------------------- |
| Local default to any GitHub development series   | After `0~`, `a` precedes `gh` in both comparators.                                                       |
| GitHub PR to merge queue to trunk                | After the common alpha prefix, `pr` precedes `queued`, which precedes `trunk`, in all three comparators. |
| GitHub development to GitHub tag                 | DEB and RPM compare `0` and `1` after `0~gh`. SemVer orders the prerelease before the tag version.       |
| Two builds in the same GitHub development series | The prefix through the last dot is common. The final decimal segments are compared as integers.          |
| GitHub tag to Ubuntu                             | The leading `0` is common. Debian orders `~` before the `u` in `ubuntu`.                                 |
| GitHub tag to Fedora                             | RPM compares the leading integers `0` and `N`, where `N >= 1`.                                           |

The local, GitHub development and GitHub tag ordering belongs to the intersection of the
DEB and RPM strict orders. Each distribution boundary uses the comparator for that format.

## Verified by

The [SMT-LIB model](SP-00028_package-release-ordering.smt2) defines the supported revision forms
as segments and encodes the DEB, RPM and SemVer comparisons separately. It checks adjacent and
nonadjacent pairs directly, as well as monotonicity within each development series. It also
checks that the modeled DEB and RPM comparators are transitive for arbitrary model values.

The initial check must return `sat` to confirm that the assumptions are consistent.
Every subsequent check looks for a counterexample to an ordering or transitivity property and
must return `unsat`. Run numbers and distribution revision numbers range over
arbitrary positive integers.

The model covers the revision forms listed above. Its constructors encode the segments directly.
A Boolean field represents the `~alpha.` suffix, so punctuation never enters the lexicographic
comparison of the fixed alphabetic fragments. The table justifies the correspondence with the
package manager specifications. The solver checks the model's ordering and transitivity.
Checking additional spellings requires extending the model or comparing them with the actual
package manager.

With `pipx` installed, run the following command from the repository root.

```sh
pipx run --spec z3-solver z3 docs/specs/SP-00028_package-release-ordering.smt2
```

[deb]: https://www.debian.org/doc/debian-policy/ch-controlfields.html#version
[rpm]: https://man7.org/linux/man-pages/man7/rpm-version.7.html
[semver]: https://semver.org/#spec-item-11
