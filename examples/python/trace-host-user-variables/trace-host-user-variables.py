# Copyright (c) 2026. The SimGrid Team. All rights reserved.
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of the license (GNU LGPL) which comes with this package.

"""
This example declares user variables associated to hosts and updates them during the simulation, so that they appear
in the trace. See the tesh file to see how to generate the traces.

Usage: trace-host-user-variables.py platform_file [other parameters]
"""

import sys
import simgrid
from simgrid import Engine, this_actor


def trace_fun():
    host = this_actor.get_host().name

    # The host has an empty HDD with a capacity of 100000 (bytes)
    simgrid.set_host_variable(host, "HDD_capacity", 100000)
    simgrid.set_host_variable(host, "HDD_utilization", 0)

    for _ in range(10):
        # Execute something, just to make the simulated time advance
        this_actor.execute(1e4)
        # ADD: after this execution, the HDD utilization increases by 100 (bytes)
        simgrid.add_host_variable(host, "HDD_utilization", 100)

    for _ in range(10):
        # Execute something, just to make the simulated time advance
        this_actor.execute(1e4)
        # SUB: after this execution, the HDD utilization decreases by 100 (bytes)
        simgrid.sub_host_variable(host, "HDD_utilization", 100)


if __name__ == '__main__':
    e = Engine(sys.argv)
    # The SimGrid options (--cfg, --log) remain in sys.argv, so we ignore them here.
    args = [arg for arg in sys.argv[1:] if not arg.startswith("--")]
    if not args:
        raise AssertionError(f"Usage: {sys.argv[0]} platform_file [other parameters]")
    e.load_platform(args[0])

    # Declare the user variables
    simgrid.declare_host_variable("HDD_capacity")
    simgrid.declare_host_variable("HDD_utilization", "1 0 0")  # red color

    e.host_by_name("Tremblay").add_actor("master", trace_fun)

    e.run()

    # Get the declared user variables
    if host_variables := simgrid.get_host_variables():
        this_actor.info("Declared host variables:")
        for variable in sorted(host_variables):
            this_actor.info(variable)

    if simgrid.get_link_variables():
        raise AssertionError("Should not have any declared link variable!")
