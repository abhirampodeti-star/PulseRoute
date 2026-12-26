"""Interactive figures. Only the recorded metrics are plotted."""
import plotly.graph_objects as go

from trials import STREAMS

MINT, BLUE, GOLD, LILAC = "#4de1c3", "#709fff", "#f6b96c", "#be98ff"
INK, MUTED, GRID = "#edf3fc", "#acbbd1", "#273448"


def style(fig, height=294, *, legend=True):
    fig.update_layout(
        template="none", height=height, margin=dict(l=6, r=10, t=12, b=2),
        font=dict(family="Inter, system-ui, sans-serif", color=MUTED, size=12),
        paper_bgcolor="rgba(0,0,0,0)", plot_bgcolor="rgba(0,0,0,0)",
        hoverlabel=dict(bgcolor="#1c2a40", bordercolor="#3c516c",
                        font=dict(size=13, color=INK)),
        showlegend=legend, legend=dict(orientation="h", yanchor="top", y=-.17, x=0,
                                        font=dict(color="#cbd6e8", size=12)),
        hovermode="x unified", dragmode=False,
    )
    fig.update_xaxes(showgrid=False, fixedrange=True, ticklen=0, automargin=True)
    fig.update_yaxes(gridcolor=GRID, gridwidth=1, zeroline=False, fixedrange=True,
                     ticklen=0, automargin=True, nticks=5)
    return fig


def delivery(values, names, multi, focus):
    second = "brake_dsr" if multi else "dsr"
    fig = go.Figure()
    for key, label, color in [("udr", "Utility delivered", MINT),
                              (second, "Brake deadlines" if multi else "Deadlines met", BLUE)]:
        ys = values[key].tolist()
        fig.add_bar(x=list(names.values()), y=ys, name=label, marker_color=color,
                    marker_opacity=[1 if k == focus else .78 for k in names],
                    hovertemplate="%{fullData.name} · %{y:.3%}<extra></extra>",
                    text=[f"{v:.2%}" if v < .01 else f"{v:.1%}" for v in ys],
                    textposition="outside", cliponaxis=False,
                    textfont=dict(color=INK, size=11))
    style(fig)
    top = max(values.udr.max(), values[second].max()) or 1
    fig.update_yaxes(tickformat=".1%" if top < .1 else ".0%", range=[0, 1.2 * top])
    fig.update_layout(bargap=.33, bargroupgap=.09, barcornerradius=4,
                      uniformtext=dict(minsize=10, mode="hide"))
    return fig


def latency(values, names, focus):
    fig = go.Figure()
    for (key, name), color in zip(names.items(), [GOLD, BLUE, LILAC, MINT, "#f18eaa"]):
        fig.add_scatter(x=["P50", "P95", "P99"], y=values.loc[key, ["p50_ms", "p95_ms", "p99_ms"]].tolist(),
                        name=name, mode="lines+markers", marker=dict(size=8, color=color),
                        line=dict(color=color, width=3.5 if key == focus else 2),
                        hovertemplate="%{fullData.name} · %{y:,.2f} ms<extra></extra>")
    style(fig)
    fig.update_yaxes(ticksuffix=" ms", rangemode="tozero", tickformat=",.0f")
    return fig


def deadlines(values, names):
    z = values[list(STREAMS)].T.to_numpy().tolist()
    fig = go.Figure(go.Heatmap(
        z=z, x=list(names.values()), y=list(STREAMS.values()), zmin=0, zmax=1,
        colorscale=[[0, "#1b2942"], [.4, "#275575"], [.7, "#23817e"], [1, "#117464"]],
        xgap=4, ygap=4, showscale=False, texttemplate="%{z:.1%}",
        textfont=dict(color=INK, size=12),
        hovertemplate="%{x} · %{y}<br>%{z:.3%} on time<extra></extra>"))
    style(fig, 290, legend=False)
    fig.update_layout(hovermode="closest")
    fig.update_yaxes(autorange="reversed", showgrid=False, dtick=1)
    return fig


def traffic(values, names):
    fig = go.Figure()
    for key, name, color in [("a", "Path A", MINT), ("b", "Path B", LILAC)]:
        fig.add_bar(x=list(names.values()), y=values[f"{key}_transmissions"].tolist(),
                    name=name, marker_color=color, hovertemplate="%{fullData.name} · %{y:,.1f} packets<extra></extra>")
    style(fig)
    fig.update_layout(barmode="stack", bargap=.44, barcornerradius=5)
    return fig


def overhead(values, names, multi):
    fig = go.Figure()
    if multi:
        share = values.replica_bytes / values.forward_bytes.replace(0, float("nan"))
        label = "Replica share"
    else:
        share = values.retry_ratio
        label = "Retry share"
    fig.add_bar(y=list(names.values()), x=share.tolist(), orientation="h",
                marker_color=GOLD, texttemplate="%{x:.2%}", textposition="outside",
                textfont=dict(color=INK), cliponaxis=False,
                hovertemplate="%{y} · %{x:.3%}<extra></extra>", name=label)
    style(fig, 200, legend=False)
    fig.update_layout(hovermode="closest", bargap=.5, barcornerradius=4)
    fig.update_yaxes(autorange="reversed", showgrid=False, dtick=1)
    fig.update_xaxes(range=[0, max(.0001, share.max()) * 1.55], showticklabels=False)
    return fig
