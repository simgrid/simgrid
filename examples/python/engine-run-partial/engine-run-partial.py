# Copyright (c) 2026. The SimGrid Team. All rights reserved.
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of the license (GNU LGPL) which comes with this package.

"""
This example shows how to use Engine.run_until() to simulate only up to a given point in time, so that the main
program can inspect the simulation before resuming it.

Usage: engine-run-partial.py platform_file [other parameters]
"""

import sys
from simgrid import Engine, this_actor


def runner(activity):
    """This actor simply executes and waits for the activity it got as a parameter."""
    activity.start()
    activity.wait()

    this_actor.info("Goodbye now!")


if __name__ == '__main__':
    e = Engine(sys.argv)
    if len(sys.argv) < 2:
        raise AssertionError(f"Usage: {sys.argv[0]} platform_file [other parameters]")
    e.load_platform(sys.argv[1])

    fafard = e.host_by_name("Fafard")

    activity = fafard.exec_init(fafard.speed * 10)
    fafard.add_actor("runner", runner, activity)

    while activity.remaining > 0:
        this_actor.info(f"Remaining amount of flops: {activity.remaining:g} ({100 * activity.remaining_ratio:.0f}%)")
        e.run_until(e.clock + 1)

    this_actor.info(f"Simulation time {e.clock:g}")
