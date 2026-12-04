# Copyright (c) 2026. The SimGrid Team. All rights reserved.
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of the license (GNU LGPL) which comes with this package.

"""
This example declares user variables associated to links and updates them during the simulation, so that they appear
in the trace. Instead of naming the links, it gives the source and destination hosts of a route: the variable is then
updated on every link of the route between these hosts. See the tesh file to see how to generate the traces.

Usage: trace-route-user-variables.py platform_file [other parameters]
"""

import sys
import simgrid
from simgrid import Engine, this_actor


def trace_fun():
    # Set the Link_Capacity variable
    simgrid.declare_link_variable("Link_Capacity")
    simgrid.set_link_variable("Tremblay", "Bourassa", "Link_Capacity", 12.34)
    simgrid.set_link_variable("Fafard", "Ginette", "Link_Capacity", 56.78)

    # Set the Link_Utilization variable
    simgrid.declare_link_variable("Link_Utilization", "0.9 0.1 0.1")
    simgrid.set_link_variable("Tremblay", "Bourassa", "Link_Utilization", 1.2)
    simgrid.set_link_variable("Fafard", "Ginette", "Link_Utilization", 3.4)

    # Run the simulation, and update the variables accordingly
    for _ in range(10):
        this_actor.execute(1e6)
        # Add to the link user variables
        simgrid.add_link_variable("Tremblay", "Bourassa", "Link_Utilization", 5.6)
        simgrid.add_link_variable("Fafard", "Ginette", "Link_Utilization", 7.8)

    for _ in range(10):
        this_actor.execute(1e6)
        # Subtract from the link user variables
        simgrid.sub_link_variable("Tremblay", "Bourassa", "Link_Utilization", 3.4)
        simgrid.sub_link_variable("Fafard", "Ginette", "Link_Utilization", 5.6)


if __name__ == '__main__':
    e = Engine(sys.argv)
    # The SimGrid options (--cfg, --log) remain in sys.argv, so we ignore them here.
    args = [arg for arg in sys.argv[1:] if not arg.startswith("--")]
    if not args:
        raise AssertionError(f"Usage: {sys.argv[0]} platform_file [other parameters]")
    e.load_platform(args[0])

    e.host_by_name("Tremblay").add_actor("master", trace_fun)
    for host in ("Tremblay", "Jupiter", "Fafard", "Ginette", "Bourassa"):
        e.host_by_name(host).add_actor("worker", trace_fun)

    e.run()
