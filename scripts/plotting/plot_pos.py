from argparse import ArgumentParser
from pathlib import Path

import matplotlib.dates as mdates
import matplotlib.pyplot as plt
import numpy as np
import pandas as pd
from matplotlib.gridspec import GridSpec
from parse_pvt import _detect_format, blh2xyz, parse_solution, xyz2enu

# GGA-style modes of parse_pvt (.pos Q is mapped onto them): 2 = DGPS / SBAS, 6 = PPP
QUALITY_NUM = [1, 2, 4, 5, 6]
QUALITY_LABEL = ["Single", "DGPS", "Fix", "Float", "PPP"]
COLORS_REF = ["r", "blue", "green", "orange", "purple"]
COLORS_TRG = ["#ff6347", "#87cefa", "#90ee90", "#f0e68c", "#dda0dd"]


class Plotter:
    def __init__(
        self,
        reffile: Path,
        trgfile: Path = None,
        trglabel: str = "Target",
        xyz_origin: np.ndarray = None,
    ):
        """Set up the plotter.

        Args:
            reffile (Path): Reference solution file (NMEA, RTKLIB .pos or SBF).
            trgfile (Path): Optional target solution file (NMEA, RTKLIB .pos or SBF).
            trglabel (str): Legend label for the target data.
            xyz_origin (np.ndarray): ENU origin as ECEF (m). None uses the
                median position of the reference file.
        """
        self.reffile = reffile
        self.trgfile = trgfile
        self.trglabel = trglabel
        self.xyz_origin = xyz_origin

    def plot(self, savefig: bool = False, savesbf_csv: bool = False) -> None:
        """Plot position data from reference and target files.

        Args:
            savefig (bool): Whether to save the figure instead of displaying it.
            savesbf_csv (bool): Whether to save the SBF CSV data.
        """
        # Read reference data
        df_ref = pd.DataFrame(parse_solution(self.reffile))
        if df_ref.empty:
            raise SystemExit(
                f"{self.reffile}: no position records (expected NMEA GGA, RTKLIB .pos or SBF)"
            )

        # Save SBF CSV data if requested
        if savesbf_csv and _detect_format(self.reffile) == "sbf":
            csv_filename = self.reffile.with_suffix(".csv")
            df_ref.to_csv(csv_filename, index=False)
            print(f"SBF data saved to {csv_filename}")

        if self.xyz_origin is not None:
            xyz_ref = self.xyz_origin
        else:
            # Compute median position as ground truth reference
            llh_ref = df_ref[["lat", "lon", "hgt"]].median().values
            xyz_ref = blh2xyz(
                [
                    np.radians(llh_ref[0]),
                    np.radians(llh_ref[1]),
                    llh_ref[2],
                ]
            )

        enu_ref = np.array(
            [
                xyz2enu(
                    blh2xyz(
                        [
                            np.radians(df_ref["lat"].iloc[i]),
                            np.radians(df_ref["lon"].iloc[i]),
                            df_ref["hgt"].iloc[i],
                        ]
                    ),
                    xyz_ref,
                )
                for i in range(len(df_ref))
            ]
        )
        df_ref["e"] = enu_ref[:, 0]
        df_ref["n"] = enu_ref[:, 1]
        df_ref["u"] = enu_ref[:, 2]

        # Read target data if provided
        if self.trgfile is not None:
            df_trg = pd.DataFrame(parse_solution(self.trgfile))
            if df_trg.empty:
                raise SystemExit(
                    f"{self.trgfile}: no position records (expected NMEA GGA, RTKLIB .pos or SBF)"
                )

            enu_trg = np.array(
                [
                    xyz2enu(
                        blh2xyz(
                            [
                                np.radians(df_trg["lat"].iloc[i]),
                                np.radians(df_trg["lon"].iloc[i]),
                                df_trg["hgt"].iloc[i],
                            ]
                        ),
                        xyz_ref,
                    )
                    for i in range(len(df_trg))
                ]
            )
            df_trg["e"] = enu_trg[:, 0]
            df_trg["n"] = enu_trg[:, 1]
            df_trg["u"] = enu_trg[:, 2]

        # Plot
        fig = plt.figure(figsize=(9, 4))
        gs = GridSpec(nrows=3, ncols=2, width_ratios=[1.25, 1])
        axes = [
            fig.add_subplot(gs[0, 0]),
            fig.add_subplot(gs[1, 0]),
            fig.add_subplot(gs[2, 0]),
            fig.add_subplot(gs[:, 1:]),
        ]

        axes[0].set_title("ENU timeseries", fontsize=10)
        for i, enu in enumerate(["e", "n", "u"]):
            for q, c1, c2 in zip(QUALITY_NUM, COLORS_REF, COLORS_TRG):
                # ref
                idx1 = np.where(df_ref["mode"] == q)
                z = 10 if q == 5 else 1
                x1 = df_ref["time_gpst"].values[idx1]
                y1 = df_ref[enu].values[idx1]
                axes[i].scatter(x=x1, y=y1, color=c1, marker=".", s=8, zorder=z)
                # trg
                if self.trgfile is not None:
                    idx2 = np.where(df_trg["mode"] == q)
                    x2 = df_trg["time_gpst"].values[idx2]
                    y2 = df_trg[enu].values[idx2]
                    axes[i].scatter(x=x2, y=y2, color=c2, marker=".", s=8, alpha=0.7)

            if i < 2:
                axes[i].tick_params(axis="x", labelbottom=False)
            else:
                axes[i].xaxis.set_major_formatter(mdates.DateFormatter("%H:%M"))
                axes[i].set_xlabel("time")
                axes[i].tick_params(axis="x", labelbottom=True, labelsize=9)

            axes[i].set_ylabel(f"{enu} (m)")
            xy = np.arange(-1, 1.1, 0.5)
            xyl = [f"{x:.2f}" for x in xy]
            axes[i].set_yticks(xy)
            axes[i].set_yticklabels(xyl, fontsize=9)
            axes[i].set_ylim(-1, 1)
            axes[i].grid(True, which="both", linestyle="--", linewidth=0.5)

        # 2D plot
        i += 1
        axes[i].set_title("EN 2D", fontsize=10)
        axes[i].scatter(x=0, y=0, color="b", marker="+", label="Ground Truth", zorder=100)
        for q, ql, c1, c2 in zip(QUALITY_NUM, QUALITY_LABEL, COLORS_REF, COLORS_TRG):
            # ref
            idx1 = np.where(df_ref["mode"] == q)
            x1 = df_ref["e"].values[idx1]
            y1 = df_ref["n"].values[idx1]
            axes[i].scatter(x=x1, y=y1, color=c1, marker=".", s=8, label=ql)
            # trg
            if self.trgfile is not None:
                idx2 = np.where(df_trg["mode"] == q)
                x2 = df_trg["e"].values[idx2]
                y2 = df_trg["n"].values[idx2]
                axes[i].scatter(
                    x=x2,
                    y=y2,
                    color=c2,
                    marker=".",
                    s=8,
                    label=f"{ql} ({self.trglabel})",
                    alpha=0.7,
                )

        xy = np.arange(-1, 1.1, 0.25)
        xyl = [f"{x:.2f}" for x in xy]

        axes[i].set_xlabel("e (m)")
        axes[i].set_xticks(xy)
        axes[i].set_xticklabels(xyl, fontsize=9)
        axes[i].set_xlim(-1, 1)

        axes[i].set_ylabel("n (m)")
        axes[i].set_yticks(xy)
        axes[i].set_yticklabels(xyl, fontsize=9)
        axes[i].set_ylim(-1, 1)

        axes[i].grid(True, which="both", linestyle="--", linewidth=0.5)
        axes[i].set_aspect("equal", adjustable="box")
        axes[i].legend(fontsize=8)

        plt.tight_layout()

        # Save figure
        if savefig:
            filename = f"{self.reffile.stem}_{self.trgfile.stem if self.trgfile else 'ref'}_pos.png"
            path = self.reffile.parent / filename
            fig.savefig(path, dpi=300)
            print(f"Figure saved to {path}")
        else:
            plt.show()

        # Close the figure to free memory
        plt.close(fig)


if __name__ == "__main__":
    parser = ArgumentParser(description="Plot position data from NMEA, RTKLIB .pos or SBF files.")
    parser.add_argument(
        "reffile",
        help="Reference file (NMEA, RTKLIB .pos or SBF) for plotting",
        type=Path,
    )
    parser.add_argument(
        "--trgfile",
        help="Target file (NMEA, RTKLIB .pos or SBF) for plotting",
        type=Path,
        default=None,
    )
    parser.add_argument(
        "--trglabel",
        help="Label for the target data in the legend",
        type=str,
        default="Target",
    )
    parser.add_argument(
        "--savefig",
        help="Save the figure",
        action="store_true",
    )
    parser.add_argument(
        "--savesbf-csv",
        help="Save the SBF CSV data",
        action="store_true",
    )
    origin = parser.add_mutually_exclusive_group()
    origin.add_argument(
        "--llh",
        help="ENU origin as lat,lon,h (deg, deg, ellipsoidal m); default: reference-file median",
        metavar="LAT,LON,H",
        type=str,
        default=None,
    )
    origin.add_argument(
        "--xyz",
        help="ENU origin as ECEF X,Y,Z (m); default: reference-file median. "
        "Write --xyz=-3959400.6,... when X is negative (Python < 3.14 argparse)",
        metavar="X,Y,Z",
        type=str,
        default=None,
    )
    args = parser.parse_args()

    xyz_origin = None
    for opt, value in (("--llh", args.llh), ("--xyz", args.xyz)):
        if value is None:
            continue
        try:
            vals = [float(v) for v in value.split(",")]
        except ValueError:
            vals = []
        if len(vals) != 3:
            parser.error(f"{opt} expects three comma-separated numbers, got '{value}'")
        if opt == "--llh":
            xyz_origin = blh2xyz([np.radians(vals[0]), np.radians(vals[1]), vals[2]])
        else:
            xyz_origin = np.array(vals)

    plotter = Plotter(args.reffile, args.trgfile, args.trglabel, xyz_origin)
    plotter.plot(args.savefig, args.savesbf_csv)
