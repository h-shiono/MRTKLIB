#!/usr/bin/env python3
"""Check navigation output versions and observation-only conversion (#637)."""

import shutil
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory


def main():
    """Exercise the explicit, per-system and default navigation paths."""
    mrtk, nav, obs = sys.argv[1:]
    with TemporaryDirectory() as work:
        root = Path(work)
        shutil.copyfile(nav, root / "input.rnx")

        def convert(version, *args, source="input.rnx"):
            return subprocess.run(
                [mrtk, "convert", "-r", "rinex", "-v", version, *args, source],
                cwd=root,
                capture_output=True,
                text=True,
            )

        # Reject the request before truncating NAV or opening a second output.
        output = root / "out.nav"
        output.write_text("keep")
        requests = [(), ("-o", "out.obs", "-n", "out.nav")]
        requests.extend((flag, "out.nav") for flag in ("-g", "-h", "-q", "-l", "-b", "-i"))
        for args in requests:
            result = convert("4.00", *args)
            if result.returncode == 0 or "RINEX 4 navigation output" not in result.stderr:
                sys.exit(f"expected a NAV version error for {args}: {result.stderr}")
            if output.read_text() != "keep" or set(root.iterdir()) != {output, root / "input.rnx"}:
                sys.exit(f"conversion changed the output files for {args}")

        result = convert("3.04", "-n", "out.nav")
        if result.returncode or not any(
            line.startswith("J07 ") for line in output.read_text().splitlines()
        ):
            sys.exit(f"missing RINEX 3 ephemeris: {result.stderr}")

        result = convert("4.00", "-o", "out.obs", source=obs)
        if result.returncode or not (root / "out.obs").read_text().lstrip().startswith("4.00"):
            sys.exit(f"observation-only conversion failed: {result.stderr}")


if __name__ == "__main__":
    main()
