#!/usr/bin/env python3
"""gen_logo.py — Generate the MRTKLIB logo files.

Usage:
    python scripts/docs/gen_logo.py

Writes the browser tab icon and the header icon of the docs site.
docs/dev/logo.md says how other repositories take a copy.
"""

from __future__ import annotations

from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
FAVICON = ROOT / "docs" / "assets" / "brand" / "mrtklib-favicon.svg"
HEADER_ICON = ROOT / "overrides" / ".icons" / "mrtklib" / "logo.svg"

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


def svg(width: float, r_sat: float, r_rcv: float, style: str = "") -> str:
    """Return the logo in the text colour, with the given line width and dot radii."""
    x0, y0 = RECEIVER
    body = [f"<style>{style}</style>"] if style else []
    for x, y in SATELLITES:
        body.append(
            f'<line x1="{x0:.2f}" y1="{y0:.2f}" x2="{x:.2f}" y2="{y:.2f}" '
            f'stroke="currentColor" stroke-width="{width}" stroke-linecap="round"/>'
        )
    for x, y in SATELLITES:
        body.append(f'<circle cx="{x:.2f}" cy="{y:.2f}" r="{r_sat}" fill="currentColor"/>')
    body.append(f'<circle cx="{x0:.2f}" cy="{y0:.2f}" r="{r_rcv}" fill="currentColor"/>')
    return (
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64" '
        'role="img" aria-label="MRTKLIB">\n  ' + "\n  ".join(body) + "\n</svg>\n"
    )


def main() -> None:
    """Write the logo files."""
    dark = f"@media (prefers-color-scheme:dark){{svg{{color:{WHITE}}}}}"
    FAVICON.write_text(svg(1.5, 2.9, 3.2, f"svg{{color:{INK}}}{dark}"))
    HEADER_ICON.write_text(svg(2.0, 3.5, 3.9))


if __name__ == "__main__":
    main()
