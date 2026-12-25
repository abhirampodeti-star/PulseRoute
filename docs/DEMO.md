# PulseRoute | Five-minute interview demo

**Opening.** A brake alert has 20 milliseconds to arrive. A log chunk has a second. If both are ready and only one fits the congestion window, which should leave first? PulseRoute makes that choice for each eligible datagram and measures how much useful information arrives on time.

## Before the demo

Use the project root inside Ubuntu 24.04 on WSL 2 or Linux with g++, CMake, Ninja and Python 3.12 installed. Run the command once before presenting to build the C++ targets. Repeating it reuses the build. No second terminal, administrator access or Python packages are needed.

```bash
python3 scripts/demo.py
```

The first two stages use real loopback UDP sockets on available ports. The final stage simulates three network scenarios in a temporary directory, checks the generated records against the published data and exits. The command stops on a failed check.

## 0:00 to 1:00 | Send the latest position

Point to the first receiver output.

```text
RX 4 brake
RX 3 gps-new
RX 1 diagnostics
```

The sender queued four messages. The new GPS position replaced the unsent old value. The scheduler sent the brake alert first. GPS uses best effort, so the sender reports two ACKs for three delivered messages. The demo sender uses relaxed deadlines for repeatable local testing. The 20 ms deadline belongs to the simulated workload.

## 1:00 to 2:00 | Lose an acknowledgment

The relay drops the first ACK for diagnostics. Look for `RETRY 1`, `retries=1` and `duplicates=1`. The receiver already delivered the original message. It acknowledges the second copy and suppresses repeat delivery. The sender cannot tell which transmission triggered the returned ACK, so it excludes that sample from its RTT estimate.

## 2:00 to 3:00 | Compare schedulers

In the dynamic scenario the link changes from 100 to 2 to 10 Mbps. The adaptive policy delivers 51.54% of offered utility on time, compared with 50.31% for priority, 16.38% for EDF and 9.92% for FIFO. Explain why strict priority is the closest competitor. The additional 1.23 percentage points come with a higher measured dispatch cost. A different profile can change the ranking.

## 3:00 to 4:00 | Take down a path

Path A drops every packet in the middle third of the simulation. Adaptive routing meets 86% of brake deadlines, compared with 56% for A alone and 76.8% for B alone. Probes detect the failure and later recovery. The two-path controller also has extra capacity. This comparison cannot isolate a pure routing speedup.

## 4:00 to 5:00 | Price the extra copies

Across five lossy runs, critical copies deliver 243 of 250 alerts on time, versus 212 without copies. Forward traffic increases from 38,003 to 70,229 bytes. The additional 31 timely alerts cost 84.8% more traffic. Close by explaining when that cost is worth paying and why shared bottlenecks could change the result.

## Optional visual walkthrough

In the [dashboard](../README.md#benchmark-explorer), select **Scheduling → Dynamic network → Adaptive → Priority** and keep **All seeds**. Switch to **Multipath → Lossy alerts → Redundant → Adaptive** to show the trade-off. The dashboard reads the recorded CSVs. Its separate **Live UDP check** runs on the host serving Streamlit.

## Likely follow-up questions

- **Can delivery be guaranteed?** A deadline may pass before a transmission or ACK arrives. A receiver restart also clears duplicate history. This design offers bounded retries within a session.
- **Why does the poor profile perform so badly?** Propagation alone exceeds several deadlines. The adaptive sender recorded no clean RTT samples in those five trials and retained conservative pacing.
- **How does it scale?** Selection scans a bounded vector in linear time. Lookup in the reliable window costs O(log n). Receiver history grows with session length. A production design would need a bounded replay policy.
- **What would you test next?** Correlated failures and congestion on a shared physical bottleneck, with the same aggregate capacity for both controls.

[Technical report](PulseRoute-v1.0-Report.pdf) · [Architecture](DESIGN.md) · [Protocol](PROTOCOL.md) · [Reproduction](VERIFICATION.md)
