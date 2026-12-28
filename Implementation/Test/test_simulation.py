"""Run the signal simulation in fresh directories with a process-level backstop."""

import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

DEFINITION = Path(__file__).resolve().parents[2] / "Tests/signalloadtest.xml"


def run(build, case, timeout_ms, expected=None, stopped=()):
    output = build / "Output"
    revision = (build / "githash.txt").read_text().strip()
    extension = ".dll" if sys.platform == "win32" else ".so"
    runner_name = "amc_test.exe" if sys.platform == "win32" else "amc_test"
    with tempfile.TemporaryDirectory(prefix="amcf-signal-") as directory:
        work = Path(directory)
        runner = work / runner_name
        shutil.copy2(output / runner_name, runner)
        for suffix in ("core_libmc", "core_libmcdata", "core_lib3mf", "test_signalloadtest"):
            if case != "missing-plugin" or suffix != "test_signalloadtest":
                shutil.copyfile(output / (revision + "_" + suffix + extension),
                                work / (revision + "_" + suffix + extension))
        shutil.copyfile(output / (revision + "_core.data"), work / (revision + "_core.data"))
        definition = DEFINITION
        if expected:
            # Mutate only this private copy of the real two-instance definition.
            tree = ET.parse(DEFINITION)
            root = tree.getroot()
            ET.register_namespace("", root.tag[1:].split("}")[0])
            test = root.find("{*}test")
            ping = root.find("{*}statemachine")
            if case == "failed-instance":
                ping.find("{*}state/{*}outstate").set("target", "success")
            elif case == "stall":
                test.remove(test[0])  # Pong waits forever without a sender.
            elif case == "partial-start":
                test[1].set("name", "unknown")
            elif case == "invalid-reference":
                ping.find("{*}state/{*}outstate").set("target", "unknown")
            elif case == "empty":
                root.remove(test)
            definition = work / "case.xml"
            tree.write(definition, encoding="utf-8", xml_declaration=True)

        print(f"Running {case}", flush=True)
        result = subprocess.run([runner, "--testdefinition", definition, "--timeout-ms", str(timeout_ms)],
                                cwd=work, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                encoding="utf-8", errors="replace", timeout=timeout_ms / 1000 + 30)
        print(result.stdout, flush=True)
        if expected:
            fatal = [line for line in result.stdout.splitlines() if line.startswith("Fatal error:")]
            if result.returncode == 0 or not any(expected in line for line in fatal):
                raise RuntimeError(f"{case}: expected failure containing {expected!r}, got {result.returncode}")
            if case in {"missing-plugin", "invalid-reference", "empty"} and "starting instance thread" in result.stdout:
                raise RuntimeError(f"{case}: worker started despite invalid configuration")
        elif result.returncode or "Testing finished" not in result.stdout or not (work / "output.db").is_file():
            raise RuntimeError(f"{case}: incomplete simulation, exit {result.returncode}")
        for instance in stopped:
            if result.stdout.count("Stopped instance " + instance) != 1:
                raise RuntimeError(f"{case}: missing cleanup for {instance}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("--negative", action="store_true", help="Run failure and timeout controls only")
    args = parser.parse_args()
    build = args.build.resolve()
    if args.negative:
        run(build, "empty", 5000, "contains no tests")
        run(build, "missing-plugin", 5000, "Missing test library:")
        run(build, "invalid-reference", 5000, "INVALIDOUTSTATETARGET")
        run(build, "partial-start", 5000, "MACHINEINSTANCENOTFOUND", ("ping",))
        run(build, "failed-instance", 5000, "failed instance ping", ("ping", "pong"))
        run(build, "stall", 250, "timed out after 250 ms", ("pong",))
    else:
        for attempt in (1, 2):
            run(build, f"signal-load-{attempt}", 180000, stopped=("ping", "pong"))
