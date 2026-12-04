# Copyright (c) 2026. The SimGrid Team. All rights reserved.
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of the license (GNU LGPL) which comes with this package.

"""
This example passes a token around a ring of actors, one per host: each actor receives the token from its left
neighbor and sends it to its right neighbor, and the last one sends it back to the first one.

Usage: app-token-ring.py platform_file [other parameters]
"""

import sys
from simgrid import Engine, Mailbox, this_actor

TOKEN_SIZE = 1_000_000  # The token is 1MB long


def relay_runner(host_count):
    try:
        rank = int(this_actor.get_name())
    except ValueError as err:
        raise ValueError(f"Actors of this example must have a numerical name, not {this_actor.get_name()}") from err

    my_mailbox = Mailbox.by_name(str(rank))
    # The last actor sends the token back to rank 0, the others send it to their right neighbor (rank+1)
    neighbor_mailbox = Mailbox.by_name("0" if rank + 1 == host_count else str(rank + 1))

    if rank == 0:
        # The root actor (rank 0) first sends the token then waits to receive it back
        this_actor.info(f'Host "{rank}" send \'Token\' to Host "{neighbor_mailbox.name}"')
        neighbor_mailbox.put("Token", TOKEN_SIZE)
        token = my_mailbox.get()
        this_actor.info(f'Host "{rank}" received "{token}"')
    else:
        token = my_mailbox.get()
        this_actor.info(f'Host "{rank}" received "{token}"')
        this_actor.info(f'Host "{rank}" send \'Token\' to Host "{neighbor_mailbox.name}"')
        neighbor_mailbox.put(token, TOKEN_SIZE)


if __name__ == '__main__':
    e = Engine(sys.argv)
    if len(sys.argv) < 2:
        raise AssertionError(f"Usage: {sys.argv[0]} platform_file [other parameters]")
    e.load_platform(sys.argv[1])

    hosts = e.all_hosts
    this_actor.info(f"Number of hosts '{len(hosts)}'")
    for rank, host in enumerate(hosts):
        # Give a unique rank to each host and create a relay_runner actor on each
        host.add_actor(str(rank), relay_runner, len(hosts))

    e.run()
    this_actor.info(f"Simulation time {e.clock:g}")
