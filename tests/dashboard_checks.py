"""Run with the Python environment described in Requirements.txt."""
import sys
import tempfile
import unittest
from io import BytesIO
from pathlib import Path

import pandas as pd

DASH = Path(__file__).resolve().parents[1] / "dashboard"
sys.path.insert(0, str(DASH))
from trials import PATHS, SCENARIOS, SOURCE, csv_bytes, load_trials, means, rate, select
import plots


class TrialTests(unittest.TestCase):
    def test_coverage(self):
        for multi, expected in ((False, 150), (True, 80)):
            trials = load_trials(multi)
            self.assertEqual(len(trials), expected)
            self.assertEqual(trials.seed.nunique(), 5)

    def test_aggregates(self):
        for multi in (False, True):
            trials = load_trials(multi)
            reference = pd.read_csv(SOURCE / ("path_summary.csv" if multi else "summary.csv"))
            if not multi:
                reference = pd.concat([reference, pd.read_csv(SOURCE / "wfq_summary.csv")])
            for scenario in (PATHS if multi else SCENARIOS):
                avg = means(select(trials, scenario, None), multi)
                control = reference.loc[reference.scenario == scenario].set_index("routing" if multi else "policy")
                for name in control:
                    if name.startswith("mean_"):
                        key = name[5:]
                        for policy, score in avg[key].items():
                            self.assertAlmostEqual(score, control.loc[policy, name], delta=1e-6)

    def test_seed_and_export(self):
        rows = select(load_trials(True), "alerts", 23)
        self.assertEqual(len(rows), 4)
        chosen = rows.loc[rows.routing == "redundant"]
        exported = pd.read_csv(BytesIO(csv_bytes(chosen)))
        self.assertEqual(len(exported), 1)
        self.assertEqual(exported.iloc[0].seed, 23)
        self.assertAlmostEqual(exported.iloc[0].udr, chosen.iloc[0].udr)

    def test_profile_keys(self):
        rows = load_trials(False)
        self.assertTrue(rows.cpu_ms.gt(0).all())
        with tempfile.TemporaryDirectory() as root:
            folder = Path(root)
            for name in ["runs.csv", "profile.csv", "wfq_runs.csv", "wfq_profile.csv"]:
                df = pd.read_csv(SOURCE / name)
                if name == "profile.csv":
                    df = df.iloc[:-1]
                df.to_csv(folder / name, index=False)
            with self.assertRaises(ValueError):
                load_trials(False, folder)

    def test_format_and_blanks(self):
        self.assertEqual(rate(1200000), ("1.20", "Mbps"))
        self.assertEqual(rate(4300), ("4.3", "kbps"))
        rows = select(load_trials(True), "outage", None)
        self.assertTrue(rows.loc[rows.routing == "b_only", "a_srtt_ms"].isna().all())

    def test_loopback(self):
        import live

        executable = live.binary()
        if not executable:
            self.skipTest("Build pulse_bench for the optional UDP experiment")
        results = list(live.measure(executable))
        self.assertEqual([row["policy"] for row in results], list(live.SCHEDULERS))
        for row in results:
            self.assertEqual(row["mode"], "loopback")
            self.assertGreater(int(row["delivered"]), 0)
            self.assertLessEqual(int(row["on_time"]), int(row["delivered"]))

    def test_dashboard_controls(self):
        from streamlit.testing.v1 import AppTest

        app = AppTest.from_file(str(DASH / "app.py"), default_timeout=45).run()
        self.assertFalse(app.exception)
        self.assertEqual(len(app.get("plotly_chart")), 4)
        app.selectbox(key="policy_scenario").select("ideal").run()
        app.selectbox(key="policy_focus").select("wfq").run()
        self.assertIn("Trial data · WFQ · 5 rows", [item.label for item in app.expander])
        app.selectbox(key="policy_focus").select("fifo").run()
        self.assertNotIn("FIFO", app.selectbox(key="policy_base_fifo").options)
        app.get("button_group")[0].select("Multipath").run()
        self.assertFalse(app.exception)
        self.assertEqual(len(app.get("plotly_chart")), 3)
        app.selectbox(key="routing_scenario").select("alerts").run()
        app.selectbox(key="routing_focus").select("redundant").run()
        app.selectbox(key="routing_seed").select(23).run()
        self.assertFalse(app.exception)
        self.assertIn("Trial data · Redundant · 1 row", [item.label for item in app.expander])

    def test_chart_values(self):
        from trials import SCHEDULERS
        avg = means(select(load_trials(False), "dynamic", None), False)
        chart = plots.delivery(avg, SCHEDULERS, False, "adaptive")
        self.assertEqual(list(chart.data[0].y), avg.udr.tolist())
        self.assertEqual(list(chart.data[1].y), avg.dsr.tolist())
        self.assertEqual(plots.latency(avg, SCHEDULERS, "adaptive").data[3].y[1],
                         avg.loc["adaptive", "p95_ms"])


if __name__ == "__main__":
    unittest.main()
