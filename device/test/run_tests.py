"""Compatibility wrapper for the firmware's native PlatformIO test environments."""

import argparse
from pathlib import Path
import subprocess


DEVICE = Path(__file__).resolve().parents[1]
SUITES = ("scheduler", "core", "mesh", "log", "metrics")


def run(suites, platforms, sanitize=False):
    command = ["pio", "test", "-d", str(DEVICE)]
    for platform in platforms:
        environment = f"native-{platform.lower()}"
        if sanitize:
            environment += "-sanitize"
        command += ["-e", environment]
    for suite in suites:
        command += ["-f", f"native/test_{suite}"]
    subprocess.run(command, check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--suite", choices=SUITES, action="append")
    parser.add_argument("--platform", choices=["ESP32", "ESP8266"], action="append")
    parser.add_argument("--sanitize", action="store_true", help="enable ASan and UBSan")
    args = parser.parse_args()
    run(args.suite or SUITES, args.platform or ["ESP32", "ESP8266"], args.sanitize)
