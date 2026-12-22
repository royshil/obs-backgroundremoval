#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
#
# /// script
# requires-python = ">=3.9"
# dependencies = []
# ///

import json
import math
import os
import re
import shutil
from collections import Counter
from datetime import datetime, timedelta, timezone
from html import escape
from itertools import accumulate
from pathlib import Path
from tempfile import TemporaryDirectory
from urllib.parse import quote, urlencode
from urllib.request import Request, urlopen


DOCS = Path(__file__).resolve().parent
BUILD = DOCS / "build"
SITE = DOCS / "build_site"
REPOSITORY_API = "https://api.github.com/repos/royshil/obs-backgroundremoval"
RELEASES_API = f"{REPOSITORY_API}/releases"
SITE_FILES = (
    "404.html",
    "demo-curtain.webp",
    "favicon.ico",
    "global.css",
    "index.html",
    "logo.html",
    "logo.svg",
    "ui-fieldset-checkable.js",
    "usage.html",
)


def fetch_json(url):
    headers = {
        "Accept": "application/vnd.github+json",
        "X-GitHub-Api-Version": "2026-03-10",
        "User-Agent": "obs-backgroundremoval-document-generator",
    }
    if token := os.environ.get("GITHUB_TOKEN"):
        headers["Authorization"] = f"Bearer {token}"
    with urlopen(Request(url, headers=headers), timeout=30) as response:
        return json.load(response)


def fetch_releases():
    releases = []
    page = 1
    while True:
        query = urlencode({"per_page": 100, "page": page})
        batch = fetch_json(f"{RELEASES_API}?{query}")
        releases.extend(item for item in batch if not item["draft"] and item["published_at"])
        if len(batch) < 100:
            break
        page += 1
    return releases, fetch_json(f"{RELEASES_API}/latest")


def fetch_star_history():
    weeks = []
    for page in range(1, 101):
        query = urlencode({"per_page": 30, "page": page})
        batch = fetch_json(f"{REPOSITORY_API}/stargazers/history?{query}")
        weeks.extend(batch)
        if len(batch) < 30:
            break
    return weeks


def star_history_points(weeks, captured_at):
    stars_by_month = Counter()
    for week in weeks:
        start = datetime.fromtimestamp(week["week"], tz=timezone.utc)
        for offset, stars in enumerate(week["days"]):
            day = start + timedelta(days=offset)
            if day <= captured_at and stars:
                stars_by_month[day.replace(day=1, hour=0, minute=0, second=0)] += stars

    if not stars_by_month:
        return [(captured_at, 0)]
    months = sorted(stars_by_month)
    first_month = months[0]
    points = [(first_month, 0)]
    for month, total in zip(months, accumulate(stars_by_month[month] for month in months)):
        next_month = (month + timedelta(days=32)).replace(day=1)
        points.append((min(next_month, captured_at), total))
    points.append((captured_at, points[-1][1]))
    return points


def download_trend_points(releases, captured_at):
    downloads_by_date = Counter()
    for release in releases:
        published = datetime.fromisoformat(release["published_at"].replace("Z", "+00:00"))
        downloads_by_date[published] += sum(asset["download_count"] for asset in release["assets"])
    dates = sorted(downloads_by_date)
    points = [(dates[0], 0)]
    points.extend(zip(dates, accumulate(downloads_by_date[date] for date in dates)))
    points.append((captured_at, points[-1][1]))
    return points


def chart_svg(title, description, points, color, dark_color, captured_at, *, downloads=False):
    left, top, right, bottom = 90, 16, 772, 226
    start, end = points[0][0], points[-1][0]
    duration = max((end - start).total_seconds(), 1)
    total = points[-1][1]
    if downloads:
        step = 1_000_000
        maximum = max(3_000_000, math.ceil(total / step) * step)
    else:
        rough_step = max(total / 5, 1)
        magnitude = 10 ** math.floor(math.log10(rough_step))
        step = next(factor * magnitude for factor in (1, 2, 5, 10) if factor * magnitude >= rough_step)
        maximum = max(step, math.ceil(total / step) * step)

    def y_position(value):
        return bottom - value / maximum * (bottom - top)

    coordinates = [
        (left + (date - start).total_seconds() / duration * (right - left), y_position(value))
        for date, value in points
    ]
    first_x, first_y = coordinates[0]
    last_x, last_y = coordinates[-1]
    path = f"M{first_x:.1f} {first_y:.1f}"
    if downloads:
        for (x, y), (next_x, next_y) in zip(coordinates[1:-1], coordinates[2:]):
            path += f" Q{x:.1f} {y:.1f} {(x + next_x) / 2:.1f} {(y + next_y) / 2:.1f}"
        path += f" Q{last_x:.1f} {last_y:.1f} {last_x:.1f} {last_y:.1f}"
    else:
        path += "".join(f" L{x:.1f} {y:.1f}" for x, y in coordinates[1:])
    area = f"M{left} {bottom} L{path[1:]} L{last_x:.1f} {bottom}Z"
    tick_values = range(0, maximum + 1, step)
    grid = " ".join(f"M{left} {y_position(value):.1f}H{right}" for value in tick_values)
    labels = [
        f"{value / 1_000_000:.1f}M" if downloads and value else f"{value:,}"
        for value in tick_values
    ]
    ticks = "\n".join(
        f'<text class="tick-label" x="{left - 8}" y="{y_position(value):.1f}" '
        f'text-anchor="end" dominant-baseline="middle">{label}</text>'
        for value, label in zip(tick_values, labels)
    )
    timestamp = captured_at.isoformat(timespec="seconds").replace("+00:00", "Z")
    callout = ""
    if downloads:
        callout = f'''
<path class="callout-line" d="M{last_x:.1f} {last_y:.1f}L652 136"/>
<circle class="callout-point" cx="{last_x:.1f}" cy="{last_y:.1f}" r="5"/>
<rect class="callout-box" x="492" y="136" width="160" height="24"/>
<text class="callout" x="572" y="153" text-anchor="middle">{total:,} downloads</text>'''
    axis_title = "Download trends" if downloads else "Star history"
    return f"""<!--
SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>

SPDX-License-Identifier: Apache-2.0
-->
<svg xmlns="http://www.w3.org/2000/svg" width="800" height="292" viewBox="0 0 800 292" role="img" aria-labelledby="title description">
<title id="title">{escape(title)}</title>
<desc id="description">{escape(description)} Total: {total:,}. Generated at {timestamp}.</desc>
<defs>
<clipPath id="chart-clip"><rect x="{left}" y="{top}" width="{right - left}" height="{bottom - top}"/></clipPath>
<linearGradient id="area" x1="0" y1="0" x2="0" y2="1">
<stop offset="0" stop-color="{color}" stop-opacity="0.32"/>
<stop offset="1" stop-color="{color}" stop-opacity="0.03"/>
</linearGradient>
<style>
.background {{ fill: #ffffff; }}
.grid {{ shape-rendering: crispEdges; stroke: #d0d7de; stroke-opacity: 0.55; }}
.axis {{ shape-rendering: crispEdges; stroke: #8c959f; }}
.date, .tick-label, .generated-at, .callout {{ font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", "Noto Sans", Helvetica, Arial, sans-serif; }}
.date, .tick-label, .generated-at {{ fill: #57606a; }}
.date {{ font-size: 12px; }} .tick-label {{ font-size: 11px; }} .generated-at {{ font-size: 10px; }}
.axis-title {{ fill: #24292f; font-family: ui-rounded, "SF Pro Rounded", "Segoe UI", "Noto Sans", sans-serif; font-size: 22px; font-style: italic; font-weight: bold; }}
.trend {{ stroke: {color}; }}
.callout {{ fill: #1f2328; font-size: 14px; font-weight: bold; }}
.callout-box, .callout-point {{ fill: #ffffff; stroke: #cf222e; stroke-width: 2; }}
.callout-line {{ fill: none; stroke: #cf222e; stroke-width: 1.5; }}
@media (prefers-color-scheme: dark) {{
.background {{ fill: #0d1117; }}
.grid {{ stroke: #30363d; stroke-opacity: 0.8; }}
.axis {{ stroke: #6e7681; }}
.date, .tick-label, .generated-at {{ fill: #8c959f; }}
.axis-title {{ fill: #c9d1d9; }}
.trend {{ stroke: {dark_color}; }}
#area stop {{ stop-color: {dark_color}; }}
.callout {{ fill: #f0f6fc; }}
.callout-box, .callout-point {{ fill: #0d1117; stroke: #ff7b72; }}
.callout-line {{ stroke: #ff7b72; }}
}}
</style>
</defs>
<rect class="background" width="800" height="292" rx="6"/>
<path class="grid" fill="none" vector-effect="non-scaling-stroke" d="{grid}"/>
<g clip-path="url(#chart-clip)">
<path fill="url(#area)" d="{area}"/>
<path class="trend" fill="none" stroke-width="3" stroke-linejoin="round" stroke-linecap="round" vector-effect="non-scaling-stroke" d="{path}"/>
</g>
<path class="axis" fill="none" vector-effect="non-scaling-stroke" d="M{left} {top}V{bottom}H{right}"/>
{ticks}
<text class="generated-at" x="104" y="36">Generated at {timestamp}</text>
<text class="date" x="{left}" y="246" text-anchor="end" transform="rotate(-60 {left} 246)">{start:%Y-%m}</text>
<text class="date" x="{right}" y="246" text-anchor="end" transform="rotate(-60 {right} 246)">{end:%Y-%m}</text>
<text class="axis-title" x="428" y="272" text-anchor="middle">{axis_title} for royshil/obs-backgroundremoval</text>{callout}
</svg>
"""


def write_charts(output, releases, weeks, captured_at):
    write_text(
        output / "star-history.svg",
        chart_svg(
            "GitHub Star History",
            "Cumulative GitHub stars by month.",
            star_history_points(weeks, captured_at),
            "#e4c663",
            "#dcb556",
            captured_at,
        ),
    )
    write_text(
        output / "download-trends.svg",
        chart_svg(
            "Download Trends",
            "Current release asset download counts grouped by release publication date.",
            download_trend_points(releases, captured_at),
            "#0969da",
            "#58a6ff",
            captured_at,
            downloads=True,
        ),
    )


def release_tag(release):
    tag = release["tag_name"]
    if not re.fullmatch(r"[A-Za-z0-9._-]+", tag) or tag in {".", ".."}:
        raise ValueError(f"Invalid release tag: {tag!r}")
    return tag


def page(title, body):
    return f"""<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; script-src 'none'; style-src 'self'; style-src-attr 'none'; img-src 'self'; base-uri 'none'; form-action 'none'">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{escape(title)}</title>
<link rel="stylesheet" href="global.css">
<link rel="canonical" href="https://royshil.github.io/obs-backgroundremoval/versions.html">
<link rel="icon" href="logo.svg" type="image/svg+xml">
<link rel="icon" href="favicon.ico" sizes="16x16 24x24 32x32 48x48 256x256">
<meta name="description" content="Release dates and links to each version of OBS Background Removal on GitHub.">
</head>
<body>
<main>
{body}
</main>
<footer>
Copyright &copy; 2021-2026 Roy Shilkrot and &copy; 2023-2026 Kaito Udagawa.<br>
Licensed under the GNU General Public License v3.0 or later.
</footer>
</body>
</html>
"""


def version_history(releases, latest_tag):
    items = []
    for release in releases:
        tag = release_tag(release)
        published = escape(release["published_at"])
        latest = " <strong>(Latest)</strong>" if tag == latest_tag else ""
        items.append(
            f'<li><a href="versions/{quote(tag)}.html">{escape(tag)}</a> '
            f'<time datetime="{published}">{published[:10]}</time>{latest}</li>'
        )
    return page(
        "Version History - OBS Background Removal",
        '<h1>Version History</h1>\n<h2>OBS Background Removal</h2>\n'
        "<ul>\n" + "\n".join(items) + "\n</ul>\n"
        '<nav><a href="index.html">Back to Top</a></nav>',
    )


def release_page(release):
    tag = release_tag(release)
    title = f"obs-backgroundremoval {escape(tag)}"
    canonical = f"https://royshil.github.io/obs-backgroundremoval/versions/{quote(tag)}.html"
    date = escape(release["published_at"][:10])
    url = escape(release["html_url"])
    return f"""<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; script-src 'none'; style-src 'self'; style-src-attr 'unsafe-inline'; img-src 'self'; base-uri 'none'; form-action 'none'">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{title}</title>
<link rel="stylesheet" href="../global.css">
<link rel="canonical" href="{canonical}">
<link rel="icon" href="../logo.svg" type="image/svg+xml">
<link rel="icon" href="../favicon.ico" sizes="16x16 24x24 32x32 48x48 256x256">
<meta name="description" content="Release information for {title}">
</head>
<body>
<main>

<header style="display: flex; align-items: center; gap: 10px;">
<a href="../logo.html"><img src="../logo.svg" alt="obs-backgroundremoval logo" width="50" height="50"></a>
<h1>{title}</h1>
</header>

<project-links>
<nav aria-label="Project links">
<a href="https://github.com/royshil/obs-backgroundremoval" target="_blank" rel="noopener noreferrer">View on GitHub</a>
<a class="youtube" href="https://www.youtube.com/playlist?list=PLfd4SnaQQz_DVr_18OQozucYmiC56rRhy" target="_blank" rel="noopener noreferrer">YouTube Tutorials</a>
</nav>
</project-links>

<p>The release date of {title} is <time datetime="{date}">{date}</time>. View <a href="{url}">{title} on GitHub</a>.</p>

<nav aria-label="Site Navigation">
<ul>
<li><a href="../index.html">Home</a></li>
<li><a href="../usage.html">Usage</a></li>
<li><a href="../logo.html">Logo</a></li>
<li><a href="../versions.html">Version History</a></li>
</ul>
</nav>

</main>

<footer>Copyright 2021-2026 Roy Shilkrot and 2023-2026 Kaito Udagawa.</footer>

</body>
</html>
"""


def write_text(path, content):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(content, encoding="utf-8")


def write_redirect(path, target):
    write_text(
        path,
        '<!doctype html>\n'
        '<title>Redirecting</title>\n'
        f'<meta http-equiv="refresh" content="0; url={escape(target)}">\n',
    )


def build_site(output, releases, latest):
    latest_tag = release_tag(latest)
    if not releases:
        raise ValueError("No published releases found")
    for name in SITE_FILES:
        shutil.copyfile(DOCS / name, output / name)
    shutil.copytree(DOCS / "specs", output / "specs")
    write_redirect(output / "usage/index.html", "../usage.html")
    write_redirect(output / "versions/index.html", "../versions.html")
    write_text(output / "versions.html", version_history(releases, latest_tag))
    for release in releases:
        tag = release_tag(release)
        write_text(output / f"versions/{tag}.html", release_page(release))
        write_redirect(output / f"versions/{tag}/index.html", f"../{quote(tag)}.html")
    write_text(output / "metadata/latest-version.txt", latest_tag)


def main():
    releases, latest = fetch_releases()
    weeks = fetch_star_history()
    captured_at = datetime.now(timezone.utc)
    BUILD.mkdir(exist_ok=True)
    with TemporaryDirectory(prefix="site-", dir=BUILD) as temporary:
        output = Path(temporary)
        build_site(output, releases, latest)
        write_charts(output, releases, weeks, captured_at)
        if SITE.exists():
            shutil.rmtree(SITE)
        output.rename(SITE)
    print(f"Wrote {SITE}")


if __name__ == "__main__":
    main()
