# Copyright (c) 2026. The SimGrid Team. All rights reserved.
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of the license (GNU LGPL) which comes with this package.

"""
This example broadcasts a file along a chain of peers: the broadcaster first tells each peer who precedes and follows
it in the chain, then sends the file piece by piece to the first peer. Each peer forwards the pieces it receives to the
next peer of the chain, without waiting for the whole file.

Usage: app-chainsend.py platform_file [other parameters]
"""

import sys
from dataclasses import dataclass
from typing import Optional
from simgrid import ActivitySet, Engine, Mailbox, this_actor

PIECE_SIZE = 65536
MESSAGE_BUILD_CHAIN_SIZE = 40
MESSAGE_SEND_DATA_HEADER_SIZE = 1


@dataclass
class ChainMessage:
    prev: Optional[Mailbox]
    next: Optional[Mailbox]
    num_pieces: int


class FilePiece:
    """A piece of the file. Its content does not matter: only its size is simulated."""


class Peer:
    def __init__(self):
        self.prev = None
        self.next = None
        self.me = Mailbox.by_name(this_actor.get_host().name)
        self.pending_recvs = ActivitySet()
        self.pending_sends = ActivitySet()
        self.received_bytes = 0
        self.received_pieces = 0
        self.total_pieces = 0

    def join_chain(self):
        msg = self.me.get()
        self.prev = msg.prev
        self.next = msg.next
        self.total_pieces = msg.num_pieces
        this_actor.debug(f"Peer {self.me.name} got a 'BUILD_CHAIN' message "
                         f"(prev: {self.prev.name if self.prev else None} / "
                         f"next: {self.next.name if self.next else None})")

    def forward_file(self):
        while self.received_pieces < self.total_pieces:
            self.pending_recvs.push(self.me.get_async())

            comm = self.pending_recvs.wait_any()
            this_actor.debug(f"Peer {self.me.name} got a 'SEND_DATA' message")
            if self.next is not None:
                this_actor.debug(f"Sending (asynchronously) from {self.me.name} to {self.next.name}")
                piece = comm.get_payload()
                self.pending_sends.push(self.next.put_async(piece, MESSAGE_SEND_DATA_HEADER_SIZE + PIECE_SIZE))

            self.received_pieces += 1
            self.received_bytes += PIECE_SIZE
            this_actor.debug(f"{self.received_pieces} pieces received, {self.received_bytes} bytes received")


class Broadcaster:
    def __init__(self, host_count, piece_count):
        self.piece_count = piece_count
        self.mailboxes = [Mailbox.by_name(f"node-{i}.simgrid.org") for i in range(1, host_count + 1)]
        self.first = self.mailboxes[0] if self.mailboxes else None

    def build_chain(self):
        for i, mailbox in enumerate(self.mailboxes):
            prev = self.mailboxes[i - 1] if i > 0 else None
            next_ = self.mailboxes[i + 1] if i < len(self.mailboxes) - 1 else None
            this_actor.debug(f'Building chain--broadcaster:"{this_actor.get_host().name}" dest:"{mailbox.name}" '
                             f'prev:"{prev.name if prev else None}" next:"{next_.name if next_ else None}"')
            # Send the message to the current peer
            mailbox.put(ChainMessage(prev, next_, self.piece_count), MESSAGE_BUILD_CHAIN_SIZE)

    def send_file(self):
        pending_sends = ActivitySet()
        for current_piece in range(self.piece_count):
            this_actor.debug(f"Sending (send) piece {current_piece} from {this_actor.get_host().name} "
                             f"into mailbox {self.first.name}")
            pending_sends.push(self.first.put_async(FilePiece(), MESSAGE_SEND_DATA_HEADER_SIZE + PIECE_SIZE))
        pending_sends.wait_all()


def peer():
    p = Peer()

    start_time = Engine.clock
    p.join_chain()
    p.forward_file()

    p.pending_sends.wait_all()
    end_time = Engine.clock

    this_actor.info(f"### {end_time - start_time:f} {p.received_bytes} bytes "
                    f"(Avg {p.received_bytes / 1024.0 / 1024.0 / (end_time - start_time):f} MB/s); "
                    "copy finished (simulated).")


def broadcaster(host_count, piece_count):
    bc = Broadcaster(host_count, piece_count)
    bc.build_chain()
    bc.send_file()


if __name__ == '__main__':
    e = Engine(sys.argv)
    if len(sys.argv) < 2:
        raise AssertionError(f"Usage: {sys.argv[0]} platform_file [other parameters]")
    e.load_platform(sys.argv[1])

    e.host_by_name("node-0.simgrid.org").add_actor("broadcaster", broadcaster, 8, 256)
    for i in range(1, 9):
        e.host_by_name(f"node-{i}.simgrid.org").add_actor("peer", peer)

    e.run()
    this_actor.info(f"Total simulation time: {e.clock:e}")
