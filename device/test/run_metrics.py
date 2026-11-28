"""Compile and run the real firmware renderer with minimal host Arduino adapters."""

from run_tests import run


if __name__ == "__main__":
    run(["metrics"], ["ESP32"])
