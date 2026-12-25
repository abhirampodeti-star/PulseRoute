"""PulseRoute's recorded performance explorer. Run with streamlit run dashboard/app.py."""
from base64 import b64encode
from pathlib import Path

import pandas as pd
import streamlit as st

import plots
from live import loopback
from trials import (CONDITIONS, HOST, PATHS, ROUTES, SCENARIOS, SCHEDULERS,
                    csv_bytes, load_trials, means, rate, select)

HERE = Path(__file__).resolve().parent
st.set_page_config(page_title="PulseRoute · Benchmark explorer", page_icon=":material/monitoring:",
                   layout="wide", initial_sidebar_state="collapsed")
st.html(HERE / "style.css")


def svg_image(svg):
    encoded = b64encode(svg.encode()).decode("ascii")
    return f'<img alt="" src="data:image/svg+xml;base64,{encoded}">'


def icon(path, color):
    return svg_image(f'<svg xmlns="http://www.w3.org/2000/svg" width="22" height="22" viewBox="0 0 24 24" fill="none" stroke="{color}" '
            f'stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">{path}</svg>')


ICONS = [
    '<circle cx="12" cy="12" r="9"/><circle cx="12" cy="12" r="5"/><circle cx="12" cy="12" r="1"/>',
    '<circle cx="12" cy="13" r="8"/><path d="M10 2h4m-2 3V2m6 5 2-2M8 13l3 3 5-6"/>',
    '<path d="M3 7h16m-4-4 4 4-4 4M21 17H5m4-4-4 4 4 4"/>',
    '<path d="M2 12h5l3-8 4 16 3-8h5"/>',
]
COLORS = [plots.MINT, plots.BLUE, plots.LILAC, plots.GOLD]


def tile(index, title, current, reference, base, kind):
    glyph = icon(ICONS[index], COLORS[index])
    if pd.isna(current):
        number, unit, delta = "—", "", "No samples"
    elif kind == "ratio":
        number, unit = f"{100 * current:.2f}", "%"
        delta = f"{100 * (current-reference):+.2f} pp"
    elif kind == "rate":
        number, unit = rate(current)
        delta = f"{(current-reference)/1000:+,.1f} kbps"
    else:
        number, unit = f"{current:,.1f}", "ms"
        delta = f"{current-reference:+,.1f} ms"
    direction = (reference-current) if kind == "latency" else (current-reference)
    tint = "up" if direction > 0 else "down" if direction < 0 else ""
    if pd.isna(reference) or pd.isna(current):
        diff = "Comparison unavailable"
    elif current == reference:
        diff = f'Same as {base}'
    else:
        diff = f'<span class="diff {tint}">{delta}</span> vs {base}'
    return (f'<section class="tile"><div class="label">{title}{glyph}</div>'
            f'<strong>{number} <small>{unit}</small></strong><div class="comp">{diff}</div></section>')


def heading(title, subtitle):
    st.html(f'<div class="panel-title">{title}</div><div class="panel-sub">{subtitle}</div>')


def chart(figure):
    st.plotly_chart(figure, theme=None, width="stretch",
                    config={"displayModeBar": False, "scrollZoom": False})


def table(data, first):
    st.dataframe(data.rename_axis(first).reset_index(), width="stretch", hide_index=True,
                 height="content")


def path_table(row):
    fields = {"transmissions": "Packets", "srtt_ms": "RTT (ms)", "samples": "RTT samples",
              "timeout_ratio": "Timeouts", "cwnd": "Window (B)", "retries": "Retries",
              "failures": "Failures", "recoveries": "Recoveries"}
    entries = {}
    for p in "ab":
        if row[f"{p}_probes"] == 0:
            continue
        record = {}
        for key, label in fields.items():
            value = row[f"{p}_{key}"]
            fmt = ".2%" if key == "timeout_ratio" else ",.2f"
            record[label] = "—" if pd.isna(value) else format(value, fmt)
        entries["Path " + p.upper()] = record
    table(pd.DataFrame.from_dict(entries, orient="index"), "Link")


with st.container(horizontal=True, vertical_alignment="center", key="nav"):
    with st.container(width="stretch"):
        logo = svg_image('''<svg xmlns="http://www.w3.org/2000/svg" width="41" height="32" viewBox="0 0 41 32" fill="none" stroke="#54e4c4"
             stroke-width="3" stroke-linejoin="round" stroke-linecap="round">
        <path d="M5 17h6l5-13 7 24 5-15 3 4h5"/><circle cx="4" cy="17" r="2.3" fill="#101b29"/>
        <circle cx="37" cy="17" r="2.3" fill="#101b29"/></svg>''')
        st.html(f'''<div class="brand">{logo}PulseRoute <span class="context">Benchmark explorer</span></div>''')
    view = st.segmented_control("View", ["Scheduling", "Multipath"], default="Scheduling", required=True,
                                label_visibility="collapsed", key="view")
multi = view == "Multipath"
names = ROUTES if multi else SCHEDULERS
scenarios = PATHS if multi else SCENARIOS
field = "routing" if multi else "policy"
try:
    data = load_trials(multi)
except (OSError, ValueError, KeyError, TypeError) as error:
    st.error(f"Cannot display the recorded trials. {error}")
    st.stop()

with st.container(key="top"):
    intro, export = st.columns([4, 1], vertical_alignment="center")
    with intro:
        title = "Multipath performance" if multi else "Scheduler performance"
        st.html(f'''<div class="labhead"><h1>{title}</h1>
        <div class="hints"><span class="tag">Simulation</span>
        {len(data)} trials &nbsp; · &nbsp; {len(scenarios)} scenarios &nbsp; · &nbsp;
        {data.seed.nunique()} seeds</div></div>''')

with st.container(key="filters"):
    a, b, c, d = st.columns([1.25, 1, 1, .8])
    scenario = a.selectbox("Network scenario", list(scenarios), format_func=scenarios.get,
                           key=field+"_scenario")
    focus = b.selectbox("Routing strategy" if multi else "Scheduler", list(names),
                        index=list(names).index("adaptive"), format_func=names.get, key=field+"_focus")
    options = [name for name in names if name != focus]
    baseline = c.selectbox("Compare with", options, format_func=names.get, key=field+"_base_"+focus)
    seed = d.selectbox("Trial seed", [None, *sorted(data.seed.unique().tolist())],
                       format_func=lambda v: "All seeds" if v is None else str(v), key=field+"_seed")

rows = select(data, scenario, seed)
filtered = rows.loc[rows[field] == focus]
values = means(rows, multi)
chosen, base = values.loc[focus], values.loc[baseline]
with export:
    st.download_button("Export CSV", csv_bytes(filtered),
                       file_name=f"pulse_{scenario}_{focus}_{'all' if seed is None else seed}.csv",
                       mime="text/csv", type="primary", width="stretch", icon=":material/download:",
                       on_click="ignore", help=f"Download {len(filtered)} selected {names[focus]} trial(s).")

st.caption(f"**{scenarios[scenario]}**　 {CONDITIONS[scenario]}")
spec = [("Utility delivered", "udr", "ratio"), ("Deadlines met", "dsr", "ratio"),
        ("Useful goodput", "useful_goodput_bps", "rate"),
        ("Brake deadlines", "brake_dsr", "ratio") if multi else ("P95 latency", "p95_ms", "latency")]
st.html('<div class="tiles">' + ''.join(
    tile(i, title, chosen[key], base[key], names[baseline], kind)
    for i, (title, key, kind) in enumerate(spec)) + '</div>')

left, right = st.columns(2)
with left.container(border=True):
    heading("Delivery by " + ("strategy" if multi else "scheduler"),
            "On-time utility and " + ("brake alerts" if multi else "messages") + " · higher is better")
    chart(plots.delivery(values, names, multi, focus))
with right.container(border=True):
    if multi:
        heading("Traffic by path", "Forward packets including retries and replicas, excluding probes")
        chart(plots.traffic(values, names))
    else:
        heading("Latency percentiles", "First arrival, including late deliveries · lower is better")
        chart(plots.latency(values, names, focus))

if multi:
    with st.container(border=True):
        heading(f"Path health · {names[focus]}", "Active paths only · a missing RTT means no usable samples")
        path_table(chosen)
left, right = st.columns(2)
with left.container(border=True):
    if multi:
        heading("Redundancy and recovery", "Mean per trial across the selected seed set")
        cols = ["forward_bytes", "replicas", "duplicates", "rerouted"]
        path_data = values[cols].rename(index=names).round(2)
        path_data.columns = ["Bytes", "Copies", "Duplicates", "Rerouted"]
        table(path_data, "Strategy")
        st.caption("Forward bytes include probes, replicas and retries. Each message counts once at delivery.")
    else:
        heading("Deadlines by stream", "Share of generated messages delivered on time")
        chart(plots.deadlines(values, names))
with right.container(border=True):
    heading("Replica overhead" if multi else "Retransmission overhead",
            "Share of forward bytes used by " + ("extra copies" if multi else "retries"))
    chart(plots.overhead(values, names, multi))
    if multi:
        st.caption(f"**{names[focus]}**　 {chosen.replica_bytes:,.1f} replica bytes per trial")
    else:
        st.caption(f"**{names[focus]}**　 {chosen.sim_drops:,.1f} simulated drops　 ·　 "
                   f"{chosen.retries:,.1f} retries per trial")
        st.caption("Drops include data and ACKs. Expired and replaced messages are counted separately.")

if not multi:
    with st.expander("Live UDP check · local loopback"):
        loopback()
    with st.expander("Loss, queue and host measurements"):
        table(values[["sim_drops", "retries", "ack_expired", "queue_expired", "replaced", "queue_mean",
                      "jain_dsr"]].rename(index=names, columns={
            "sim_drops":"Drops", "retries":"Retries", "ack_expired":"ACK expiry",
            "queue_expired":"Queue expiry", "replaced":"Replaced", "queue_mean":"Mean queue",
            "jain_dsr":"Jain fairness"}).round(3), "Scheduler")
        table(values[HOST].rename(index=names, columns=dict(zip(HOST, [
              "CPU (%)", "CPU (ms)", "Peak RSS (KiB)", "Dispatch (ns)"]))).round(2), "Scheduler")
        st.caption("CPU and memory were measured on the simulation host. They vary with hardware and load.")

with st.expander(f"Trial data · {names[focus]} · {len(filtered)} row{'s' if len(filtered) != 1 else ''}"):
    st.dataframe(filtered, hide_index=True, width="stretch")
    st.download_button("Download all strategies for this scenario", csv_bytes(rows),
                       f"pulse_{scenario}_comparison.csv", "text/csv", on_click="ignore")
with st.expander("How to read the results"):
    st.markdown("""
    Each trial generates traffic for five seconds and drains for one second. **All seeds** shows
    arithmetic means across runs, including the mean of each run's latency percentiles.
    Cards and the top CSV export follow the selected strategy. Charts retain peer strategies
    for the same scenario and seed. Changes in percentages are shown in percentage points (pp).

    **Utility delivered** weights on-time messages by their assigned value. **Deadlines met**
    counts every generated message equally. **Useful goodput** counts timely payload bits per
    second, including drain time. **Brake deadlines** uses only alerts with a 20 ms deadline.

    These are recorded simulations. The two experiments use different senders and workloads.
    Compare strategies within each view. Recorded latency distributions are available for scheduling only.
    """)
    doc = "MULTIPATH.md" if multi else "README.md"
    st.markdown(f"[Experiment design and limitations](https://github.com/abhirampodeti-star/PulseRoute/blob/v0.9/benchmarks/{doc})")
st.caption("PulseRoute　 /　 v0.9　 ·　 Recorded benchmark results")
