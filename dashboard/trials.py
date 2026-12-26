"""Load recorded PulseRoute trials and calculate unweighted per-run means."""
from pathlib import Path

import pandas as pd

SOURCE = Path(__file__).resolve().parents[1] / "benchmarks" / "results"
SCENARIOS = {
    "dynamic": "Dynamic network",
    "ideal": "Ideal network",
    "moderate": "Moderate congestion",
    "poor": "Poor network",
    "severe": "Severe loss",
    "satellite": "Satellite-like",
}
PATHS = {
    "outage": "Path A outage",
    "asymmetric": "Asymmetric links",
    "alerts": "Lossy alerts",
    "long_rtt": "Long round trip",
}
CONDITIONS = {
    "dynamic": "100 → 2 → 10 Mbps   ·   2 → 100 → 30 ms one-way delay   ·   0 → 5 → 1% loss",
    "ideal": "100 Mbps   ·   2 ms one-way delay   ·   0% loss",
    "moderate": "10 Mbps   ·   30 ms one-way delay   ·   1% loss",
    "poor": "2 Mbps   ·   100 ms one-way delay   ·   5% loss",
    "severe": "5 Mbps   ·   50 ms one-way delay   ·   15% loss",
    "satellite": "20 Mbps   ·   300 ms one-way delay   ·   2% loss",
    "outage": "Path A drops all packets in the middle third   ·   Path B stays available",
    "asymmetric": "A · 5 Mbps, 10 ms, 5% loss   /   B · 50 Mbps, 40 ms, 0.5% loss",
    "alerts": "Brake alerts only   ·   A drops 15% of packets   ·   B drops 10%",
    "long_rtt": "A · 300 ms one way   /   B · 40 ms one way   ·   Both exceed the 20 ms brake deadline",
}
SCHEDULERS = {"fifo": "FIFO", "priority": "Priority", "edf": "EDF", "adaptive": "Adaptive", "wfq": "WFQ"}
ROUTES = {"a_only": "Path A", "b_only": "Path B", "adaptive": "Adaptive", "redundant": "Redundant"}
STREAMS = {
    "brake_dsr": "Brake", "obstacle_dsr": "Obstacle", "gps_dsr": "GPS",
    "sensor_dsr": "Sensor", "camera_chunk_dsr": "Camera", "log_chunk_dsr": "Log",
}
MAIN = {"udr", "dsr", "useful_goodput_bps", "generated", "on_time", "delivered",
        "duplicates", "brake_dsr", "scenario", "seed", "mode", "duration_ms", "drain_ms"}
SCHEDULE = {"policy", "phases", *STREAMS, "avg_ms", "p50_ms", "p95_ms", "p99_ms",
            "sim_drops", "retry_ratio", "retries", "queue_expired", "replaced", "tx_bytes",
            "retry_bytes", "ack_expired", "rtt_samples", "jain_dsr", "queue_mean"}
MULTI = {"routing", "replicas", "forward_bytes", "replica_bytes", "rerouted", *(
    f"{p}_{k}" for p in "ab" for k in ("transmissions", "retries", "srtt_ms", "timeout_ratio",
                                        "failures", "recoveries", "samples", "cwnd", "probes"))}
HOST = ["cpu_pct", "cpu_ms", "peak_rss_kib", "dispatch_ns"]


def scheduler_data(root, file):
    original = pd.read_csv(root / file)
    fair = pd.read_csv(root / ("wfq_" + file))
    if list(fair.columns) != list(original.columns) or not fair["policy"].eq("wfq").all():
        raise ValueError(f"Incompatible weighted fair queueing data in {file}.")
    return pd.concat([original, fair], ignore_index=True)


def load_trials(multi, root=SOURCE):
    field = "routing" if multi else "policy"
    labels = ROUTES if multi else SCHEDULERS
    scenarios = PATHS if multi else SCENARIOS
    df = pd.read_csv(root / "path_runs.csv") if multi else scheduler_data(root, "runs.csv")
    missing = (MAIN | (MULTI if multi else SCHEDULE)) - set(df)
    if missing:
        raise ValueError(f"Missing trial columns {sorted(missing)}")
    keys = ["mode", "scenario", field, "seed", "duration_ms", "drain_ms"]
    if not multi:
        keys.append("phases")
        profiles = scheduler_data(root, "profile.csv")
        df = df.merge(profiles[keys + HOST], on=keys, how="left", validate="one_to_one")
        if df[HOST].isna().any().any():
            raise ValueError("A trial is missing host measurements.")
    expected = pd.MultiIndex.from_product([scenarios, labels, [11, 23, 37, 53, 71]])
    actual = pd.MultiIndex.from_frame(df[["scenario", field, "seed"]])
    if df.empty or not actual.is_unique or len(actual.symmetric_difference(expected)):
        raise ValueError("Each scenario needs one trial per strategy and seed.")
    if not df["mode"].eq("sim").all() or not df.duration_ms.eq(5000).all() or not df.drain_ms.eq(1000).all():
        raise ValueError("Expected the published five-second simulations with one second of drain.")
    ratios = ["udr", "dsr", "brake_dsr"] if multi else ["udr", "dsr", "retry_ratio", *STREAMS]
    if not all(df[key].between(0, 1).all() for key in ratios):
        raise ValueError("Invalid benchmark ratios.")
    return df


def select(df, scenario, seed):
    rows = df.loc[df.scenario == scenario]
    return rows if seed is None else rows.loc[rows.seed == seed]


def means(rows, multi):
    field = "routing" if multi else "policy"
    return rows.groupby(field).mean(numeric_only=True).reindex(list(ROUTES if multi else SCHEDULERS))


def rate(bps):
    if bps >= 1e6:
        return f"{bps / 1e6:.2f}", "Mbps"
    return f"{bps / 1e3:.1f}", "kbps"


def csv_bytes(rows):
    return rows.to_csv(index=False, lineterminator="\n").encode()
