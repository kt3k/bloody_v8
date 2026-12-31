#!/usr/bin/env python3
"""Checks that the compiler refuses each program in compile_fail/ for the expected reason.

The first `// expect:` line of a program names the error codes, or `nothing` for a program that
the compiler must accept. These programs guard the rules that keep handles valid: a rule that stops
working in a new compiler makes no other test fail. They end in `.txt` so that `blood check` does not
load them with the package.

Usage: tools/check-compile-fail.py [NAME...]
"""

import concurrent.futures
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
CASES = ROOT / "compile_fail"

WORKSPACE = 'Workspace { members: ["v8", "case"] }\n'
PACKAGE = """Package {
    name: "compile_fail"
    deps: [Dep { name: "v8", source: .Path { path: "../v8" }, allow_ffi: true }]
}
"""


def check(case):
    text = case.read_text()
    expected = re.search(r"^// expect: (\w+(?: \w+)*)$", text, re.M)
    if not expected:
        return f"{case.name}: no `// expect: CODE` line"
    expected = expected[1]
    with tempfile.TemporaryDirectory() as tmp:
        tmp = pathlib.Path(tmp)
        (tmp / "case/src").mkdir(parents=True)
        (tmp / "workspace.blood").write_text(WORKSPACE)
        (tmp / "case/package.blood").write_text(PACKAGE)
        shutil.copy(case, tmp / "case/src/case.blood")
        shutil.copytree(ROOT / "src", tmp / "v8/src")
        shutil.copy(ROOT / "package.blood", tmp / "v8/package.blood")
        done = subprocess.run(["blood", "check"], cwd=tmp, capture_output=True, text=True)
    output = done.stdout + done.stderr
    codes = set(re.findall(r"^\[\w+\] (?:rejected|unsupported) (\w+):", output, re.M))
    if expected == "nothing":
        ok = done.returncode == 0 and not codes
    else:
        ok = done.returncode != 0 and codes == set(expected.split())
    if ok:
        return None
    return f"{case.name}: expected {expected}, got {', '.join(sorted(codes)) or 'nothing'}\n{output}"


def main():
    names = sys.argv[1:]
    cases = [CASES / f"{n}.blood.txt" for n in names] if names else sorted(CASES.glob("*.blood.txt"))
    if not cases:
        sys.exit("no programs in compile_fail/")
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        failures = [f for f in pool.map(check, cases) if f]
    for failure in failures:
        print(failure, file=sys.stderr)
    print(f"{len(cases) - len(failures)} of {len(cases)} programs behave as expected")
    sys.exit(1 if failures else 0)


main()
