# Linux and Windows development

PulseRoute uses Linux sockets, epoll and timerfd. The reference environment is Ubuntu 24.04 x86-64 with a C++20 compiler, CMake 3.20 or newer, Ninja and Python 3.12. Python is needed for the experiment drivers and integration tests. A library-only build needs just the native toolchain.

## Windows with WSL 2

For a new installation, run `wsl --install -d Ubuntu-24.04` in an administrator PowerShell. Restart if prompted and create the Ubuntu account. Verify with `wsl --list --verbose` from PowerShell. If Ubuntu is already listed with version 2, open it with `wsl -d Ubuntu-24.04`.

Run all remaining commands in Ubuntu. Keep the checkout under the Linux home directory. VS Code users can install the WSL extension in Windows and run `code .` from the repository root.

## Native dependencies

```bash
sudo apt update
sudo apt install -y build-essential git cmake ninja-build python3 python3-venv
git clone https://github.com/abhirampodeti-star/PulseRoute.git ~/PulseRoute
cd ~/PulseRoute
python3 scripts/demo.py
```

If you already have a checkout, change to its directory and skip the clone. The demo uses the Python standard library and local UDP sockets.

## Dashboard and full test suite

```bash
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r Requirements.txt
python -m pip check
bash scripts/verify.sh release
python -m streamlit run dashboard/app.py
```

Visit [localhost:8501](http://localhost:8501) in the host browser. Stop Streamlit with Ctrl+C. Activate the environment again in new shells. For the dashboard alone, the release verification step is optional.

## Optional diagnostics

Install `gdb`, `valgrind` and `tcpdump` as needed. Packet captures can be opened in Windows Wireshark. For performance counters install `linux-tools-common` and `linux-tools-generic`. WSL kernels may lack a matching perf wrapper. Test the Ubuntu binary directly if necessary.

```bash
PERF=$(find /usr/lib/linux-tools* -type f -name perf | sort -V | tail -1)
if [ -n "$PERF" ]; then "$PERF" stat -e task-clock -- sleep 1; fi
```

The optional [NetEm experiment](../benchmarks/README.md#link-model) additionally requires iproute2, network namespaces, virtual Ethernet and kernel traffic control. Use a dedicated Linux VM if the WSL kernel lacks those features.
