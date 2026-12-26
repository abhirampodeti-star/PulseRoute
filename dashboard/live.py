"""Optional loopback experiment using the existing C++ benchmark driver."""
import os
import subprocess
import sys
from pathlib import Path
from types import SimpleNamespace

import pandas as pd
import streamlit as st

from trials import SCHEDULERS, csv_bytes

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "benchmarks"))
from run import ALL_POLICIES as POLICIES, trial


def binary():
    for folder in (ROOT / "build/release", ROOT / "build"):
        target = folder / "pulse_bench"
        if target.is_file() and os.access(target, os.X_OK):
            return target
    return None


def measure(executable):
    args = SimpleNamespace(binary=executable, mode="loopback", duration_ms=500)
    for index, name in enumerate(POLICIES):
        result = trial(args, [], 11, index)
        yield dict(mode=args.mode, policy=name, seed=11, duration_ms=args.duration_ms,
                   drain_ms=1000, **result)


def show(rows):
    data = pd.DataFrame(rows)
    columns = {"policy": "Scheduler", "delivered": "Delivered", "on_time": "On time",
               "dsr": "Deadlines (%)", "udr": "Utility (%)", "p95_ms": "P95 (ms)",
               "useful_goodput_bps": "Goodput (Mbps)", "retries": "Retries"}
    display = data[list(columns)].copy()
    display["policy"] = display.policy.map(SCHEDULERS)
    for key in list(columns)[1:]:
        display[key] = pd.to_numeric(display[key])
    display[["dsr", "udr"]] *= 100
    display["useful_goodput_bps"] /= 1e6
    st.dataframe(display.rename(columns=columns).round(3), hide_index=True, width="stretch")


@st.fragment
def loopback():
    st.caption("This check runs on the dashboard host using local UDP sockets with no injected loss "
               "or delay. Each scheduler uses seed 11, 500 ms of traffic and one second of drain. "
               "The table updates after each trial. The filters above apply only to recorded data.")
    executable = binary()
    if executable is None:
        st.info("Build the benchmark with `bash run.sh` in the repository root and reload this page.")
        return
    if st.button("Run UDP check", icon=":material/play_arrow:"):
        st.session_state.live_rows = []
        progress = st.progress(0, text="Testing FIFO…")
        panel = st.empty()
        try:
            for row in measure(executable):
                rows = st.session_state.live_rows
                rows.append(row)
                with panel.container():
                    show(rows)
                if len(rows) < len(POLICIES):
                    progress.progress(len(rows) / len(POLICIES),
                                      text=f"Testing {SCHEDULERS[POLICIES[len(rows)]]}…")
        except (OSError, ValueError, KeyError, subprocess.SubprocessError) as error:
            st.error(f"Loopback check stopped. {error}")
        finally:
            progress.empty()
    elif st.session_state.get("live_rows"):
        show(st.session_state.live_rows)
    rows = st.session_state.get("live_rows", [])
    if len(rows) == len(POLICIES):
        st.download_button("Download UDP results", csv_bytes(pd.DataFrame(rows)),
                           "pulse_loopback.csv", "text/csv", on_click="ignore")
