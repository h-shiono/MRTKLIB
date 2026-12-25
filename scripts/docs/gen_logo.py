#!/usr/bin/env python3
"""gen_logo.py — Generate the MRTKLIB logo files.

Usage:
    python scripts/docs/gen_logo.py

Writes the logo variants to docs/assets/brand/ and the icon of the docs site
header to overrides/.icons/mrtklib/.  docs/dev/logo.md says which file to use
where and how other repositories take a copy.
"""

from __future__ import annotations

from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BRAND = ROOT / "docs" / "assets" / "brand"
SITE_ICON = ROOT / "overrides" / ".icons" / "mrtklib" / "logo.svg"

INK = "#1f2937"
WHITE = "#ffffff"

# Coordinates in the 64x64 viewBox.  Six GPS satellites visible from Tokyo, one
# per orbital plane, at 2026-12-26 23:00 JST (SGP4 from the CelesTrak elements
# of 2026-12-23/24), projected and centred.  They are constants on purpose: newer
# elements would move the points and change the logo.
RECEIVER = (27.57, 35.40)
SATELLITES = (
    (22.16, 48.29),  # PRN 21
    (41.07, 10.01),  # PRN 04
    (57.90, 35.85),  # PRN 07
    (6.10, 51.44),  # PRN 12
    (43.87, 53.99),  # PRN 19
    (41.26, 30.66),  # PRN 06
)

# Line width, satellite radius, receiver radius.
REGULAR = (0.95, 2.0, 2.25)
MEDIUM = (1.25, 2.4, 2.7)
SMALL = (1.5, 2.9, 3.2)
BOLD = (2.0, 3.5, 3.9)

CORNER = 14

# name: (weight, colour, background, corner radius)
VARIANTS = {
    "mrtklib-logo-ink": (REGULAR, INK, None, 0),
    "mrtklib-logo-ink-medium": (MEDIUM, INK, None, 0),
    "mrtklib-logo-ink-small": (SMALL, INK, None, 0),
    "mrtklib-logo-white": (REGULAR, WHITE, None, 0),
    "mrtklib-logo-white-medium": (MEDIUM, WHITE, None, 0),
    "mrtklib-logo-white-small": (SMALL, WHITE, None, 0),
    "mrtklib-logo-current-bold": (BOLD, "currentColor", None, 0),
    "mrtklib-logo-ink-on-white": (REGULAR, INK, WHITE, 0),
    "mrtklib-logo-white-on-ink": (REGULAR, WHITE, INK, 0),
    "mrtklib-avatar-ink-on-white": (REGULAR, INK, WHITE, CORNER),
    "mrtklib-avatar-white-on-ink": (REGULAR, WHITE, INK, CORNER),
}


def svg(weight: tuple[float, float, float], color: str, bg: str | None, corner: int) -> str:
    """Return one variant as an SVG document."""
    width, r_sat, r_rcv = weight
    x0, y0 = RECEIVER
    body = []
    if bg:
        rx = f' rx="{corner}"' if corner else ""
        body.append(f'<rect width="64" height="64"{rx} fill="{bg}"/>')
    for x, y in SATELLITES:
        body.append(
            f'<line x1="{x0:.2f}" y1="{y0:.2f}" x2="{x:.2f}" y2="{y:.2f}" '
            f'stroke="{color}" stroke-width="{width}" stroke-linecap="round"/>'
        )
    for x, y in SATELLITES:
        body.append(f'<circle cx="{x:.2f}" cy="{y:.2f}" r="{r_sat}" fill="{color}"/>')
    body.append(f'<circle cx="{x0:.2f}" cy="{y0:.2f}" r="{r_rcv}" fill="{color}"/>')
    return (
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64" '
        'role="img" aria-label="MRTKLIB">\n  ' + "\n  ".join(body) + "\n</svg>\n"
    )


def favicon() -> str:
    """Return the browser tab icon: ink, or white when the browser is in dark mode."""
    style = (
        f"<style>svg{{color:{INK}}}"
        f"@media (prefers-color-scheme:dark){{svg{{color:{WHITE}}}}}</style>"
    )
    return svg(SMALL, "currentColor", None, 0).replace("\n", f"\n  {style}\n", 1)


def main() -> None:
    """Write all logo files."""
    BRAND.mkdir(parents=True, exist_ok=True)
    SITE_ICON.parent.mkdir(parents=True, exist_ok=True)
    for name, variant in VARIANTS.items():
        (BRAND / f"{name}.svg").write_text(svg(*variant))
    SITE_ICON.write_text(svg(*VARIANTS["mrtklib-logo-current-bold"]))
    (BRAND / "mrtklib-favicon.svg").write_text(favicon())


if __name__ == "__main__":
    main()
