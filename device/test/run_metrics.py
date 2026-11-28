"""Compile and run the real firmware renderer with minimal host Arduino adapters."""

from pathlib import Path
import subprocess
import tempfile


device = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="ssm-metrics-") as temporary:
    binary = str(Path(temporary) / "test_metrics")
    subprocess.run(
        [
            "g++", "-std=c++11", "-Wall", "-Wextra", "-Wno-unused-parameter",
            "-DESP32", f"-I{device / 'test' / 'host'}", f"-I{device / 'src'}",
            str(device / "src" / "Device.cpp"),
            str(device / "test" / "test_metrics.cpp"), "-o", binary,
        ],
        check=True,
    )
    subprocess.run([binary], check=True)
