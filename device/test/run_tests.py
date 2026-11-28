"""Compile real firmware sources and run deterministic hardware-free unit tests."""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[1]
SUITES = {
    "scheduler": ["Scheduler.cpp", "Log.cpp"],
    "core": ["Device.cpp"],
    "mesh": ["Mesh.cpp"],
    "log": ["Log.cpp"],
    "metrics": ["Device.cpp"],
}


def run(suites, platforms, sanitize=False):
    with tempfile.TemporaryDirectory(prefix="ssm-tests-") as temporary:
        for platform in platforms:
            for suite in suites:
                print(f"\n=== {platform}: {suite} ===", flush=True)
                binary = str(Path(temporary) / f"{suite}-{platform}")
                command = [
                    os.environ.get("CXX", "g++"), "-std=c++11", "-g",
                    "-Wall", "-Wextra", "-Wno-unused-parameter",
                    f"-D{platform}", f"-I{DEVICE / 'test' / 'host'}",
                    f"-I{DEVICE / 'src'}",
                ]
                if sanitize:
                    command += [
                        "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                        "-fno-omit-frame-pointer",
                    ]
                command += [str(DEVICE / "src" / source) for source in SUITES[suite]]
                command += [
                    str(DEVICE / "test" / "host" / "Arduino.cpp"),
                    str(DEVICE / "test" / f"test_{suite}.cpp"), "-o", binary,
                ]
                subprocess.run(command, check=True)
                subprocess.run([binary], check=True, timeout=30)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--suite", choices=SUITES, action="append")
    parser.add_argument("--platform", choices=["ESP32", "ESP8266"], action="append")
    parser.add_argument("--sanitize", action="store_true", help="enable ASan and UBSan")
    args = parser.parse_args()
    run(args.suite or SUITES, args.platform or ["ESP32", "ESP8266"], args.sanitize)
