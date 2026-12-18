"""Rejoue exactement les suites C du script PowerShell avec GCC."""
import pathlib
import re
import subprocess
import os

root = pathlib.Path(__file__).resolve().parents[1]
os.chdir(root)
pathlib.Path("tests/bin").mkdir(exist_ok=True)
suites = re.findall(r"Name='([^']+)'; Sources=@\(([^)]*)\)", pathlib.Path("tests/run_tests.ps1").read_text())
for name, sources in suites:
    files = re.findall(r"'([^']+)'", sources)
    executable = "tests/bin/" + name + "-linux"
    print("\n== " + name, flush=True)
    subprocess.run(["gcc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                    "-Wno-sign-compare", "-Wno-format-truncation",
                    "-I.", "-Itests/include", *files, "-o", executable], check=True)
    subprocess.run([executable], check=True, timeout=30)
print(f"OK : {len(suites)} suites C")
