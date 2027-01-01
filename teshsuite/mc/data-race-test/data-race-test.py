#! /usr/bin/env python3

# Copyright (c) 2026. The SimGrid Team. All rights reserved.

# This program is free software; you can redistribute it and/or modify it
# under the terms of the license (GNU LGPL) which comes with this package.

"""Run one test of data-race-test under simgrid-mc, and check its outcome.

Usage: data-race-test.py simgrid-mc libsthread data-race-test deviations.txt test_name

The outcome is one of: race (a data race is reported), no-race (the exploration completes without finding any),
deadlock, crash (the program crashes or fails an assertion), checker-crash (simgrid-mc itself is killed by a signal),
no-transition (an actor runs for too long without reaching its next transition), timeout, unknown-test (the program
does not know the test), or other.

The expected outcome is given by the test itself: it is race if the test announces an expected race (printed by
annotations.c when the test calls ANNOTATE_EXPECT_RACE), and no-race otherwise. deviations.txt overrides it for the
tests whose outcome differs, with the reason.
"""

import os
import signal
import subprocess
import sys

# In seconds, for the whole exploration (the tests that pass take less than 30 s). The tests expected to time out only
# check that nothing happens during a shorter time.
TIMEOUT = 60
TIMEOUT_EXPECTED = 0.5

if len(sys.argv) != 6:
    print(f"Usage: {sys.argv[0]} simgrid-mc libsthread data-race-test deviations.txt test_name")
    sys.exit(1)
(_, simgrid_mc, libsthread, binary, deviations, test) = sys.argv

# Each line of deviations.txt is "test_name outcome reason", or a comment starting with '#'
expected = None
with open(deviations, encoding="utf-8") as infile:
    for line in infile:
        fields = line.split(maxsplit=2)
        if fields and fields[0] == test:
            expected = fields[1]

# The stress tests run for seconds between two transitions (ManyAccessesNoRace1Test about 9 s in one loop), close to
# the default limit of model-check/transition-timeout on a loaded machine. The limit stays below TIMEOUT, so that an
# actor that never reaches its next transition is still reported as such.
cmd = [simgrid_mc, "--cfg=model-check/reduction:odpor", "--cfg=model-check/transition-timeout:50",
       f"--cfg=model-check/setenv:LD_PRELOAD={libsthread}", "--log=no_loc", "--", binary, test]
print("$ " + " ".join(cmd), flush=True)
# Run in a new session, to kill the whole process tree on timeout and not only simgrid-mc
proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace",
                        start_new_session=True)
try:
    output = proc.communicate(timeout=TIMEOUT_EXPECTED if expected == "timeout" else TIMEOUT)[0]
    outcome = "checker-crash" if proc.returncode < 0 else "other"  # simgrid-mc itself was killed by a signal
    for (pattern, result) in [("Unknown test: ", "unknown-test"), ("Found a data race", "race"),
                              ("DEADLOCK DETECTED", "deadlock"), ("CRASH IN THE PROGRAM", "crash"),
                              ("DOES NOT REACH ITS NEXT TRANSITION", "no-transition"),
                              ("exploration ended", "no-race")]:
        if pattern in output:
            outcome = result
            break
except subprocess.TimeoutExpired:
    os.killpg(proc.pid, signal.SIGKILL)
    output = proc.communicate()[0]
    outcome = "timeout"

if expected is None:
    expected = "race" if "Expected race: " in output else "no-race"

if outcome != expected:
    # Only show the beginning and the end of the output: the program prints the same lines in each explored trace
    lines = output.splitlines()
    if len(lines) > 200:
        lines = lines[:100] + [f"[{len(lines) - 200} lines omitted]"] + lines[-100:]
    print("\n".join(lines))
    print(f"\ndata-race-test {test}: {outcome} instead of {expected}")
    sys.exit(1)
print(f"data-race-test {test}: {outcome}, as expected")
