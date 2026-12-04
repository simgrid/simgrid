# Copyright (c) 2026. The SimGrid Team. All rights reserved.
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of the license (GNU LGPL) which comes with this package.

"""
A simplified implementation of the BitTorrent protocol.

A tracker hands out lists of peers, and the peers exchange the pieces of a file among themselves, using the choking
algorithm, the "random first" and "rarest first" piece selection policies, and the end game mode.

Usage: app-bittorrent.py platform_file deployment_file
"""

import math
import random
import sys
from enum import Enum, auto
from simgrid import Actor, Engine, Mailbox, TimeoutException, this_actor

TRACKER_MAILBOX = "tracker_mailbox"
# Max number of peers sent by the tracker to clients
MAXIMUM_PEERS = 50
# Interval of time where the peer should send a request to the tracker
TRACKER_QUERY_INTERVAL = 1000
# Communication size for a task to the tracker
TRACKER_COMM_SIZE = 1
GET_PEERS_TIMEOUT = 10000.0
# Interval between each update of the choked peers
UPDATE_CHOKED_INTERVAL = 30

# User parameters for transferred file data. For the test, the default values are:
# File size: 10 pieces * 5 blocks/piece * 16384 bytes/block = 819200 bytes
FILE_PIECES = 10
PIECES_BLOCKS = 5
BLOCK_SIZE = 16384
# Number of blocks asked by each request
BLOCKS_REQUESTED = 2

SLEEP_DURATION = 1.0
BITFIELD_SIZE = 1  # Number of bytes needed to store FILE_PIECES bits, as computed in the C++ version


class MessageType(Enum):
    """Types of messages exchanged between two peers."""
    HANDSHAKE = auto()
    CHOKE = auto()
    UNCHOKE = auto()
    INTERESTED = auto()
    NOTINTERESTED = auto()
    HAVE = auto()
    BITFIELD = auto()
    REQUEST = auto()
    PIECE = auto()
    CANCEL = auto()

    @property
    def size(self):
        """Size of the message (in bytes).

        Sizes based on report by A. Legout et al, Understanding BitTorrent: An Experimental Perspective
        http://hal.inria.fr/inria-00000156/en
        """
        return MESSAGE_SIZES[self]


MESSAGE_SIZES = {MessageType.HANDSHAKE: 68, MessageType.CHOKE: 5, MessageType.UNCHOKE: 5, MessageType.INTERESTED: 5,
                 MessageType.NOTINTERESTED: 5, MessageType.HAVE: 9, MessageType.BITFIELD: 5, MessageType.REQUEST: 17,
                 MessageType.PIECE: 13, MessageType.CANCEL: 17}


class Message:
    def __init__(self, msg_type, peer_id, return_mailbox, bitfield=0, piece=0, block_index=0, block_length=0):
        self.type = msg_type
        self.peer_id = peer_id
        self.return_mailbox = return_mailbox
        self.bitfield = bitfield
        self.piece = piece
        self.block_index = block_index
        self.block_length = block_length


class TrackerQuery:
    def __init__(self, peer_id, return_mailbox):
        self.peer_id = peer_id
        self.return_mailbox = return_mailbox


class TrackerAnswer:
    def __init__(self):
        self.peers = set()  # the peer list the peer has asked for


class Tracker:
    def __init__(self, *args):
        if len(args) != 1:
            raise AssertionError("Wrong number of arguments for the tracker.")
        self.deadline = float(args[0])
        if self.deadline <= 0:
            raise AssertionError("Wrong deadline supplied")
        self.random = random.Random(42)
        self.mailbox = Mailbox.by_name(TRACKER_MAILBOX)
        self.known_peers = set()
        this_actor.info("Tracker launched.")

    def __call__(self):
        comm = None
        while Engine.clock < self.deadline:
            if comm is None:
                comm = self.mailbox.get_async()
            if comm.test():
                # Retrieve the data sent by the peer.
                query = comm.get_payload()

                # Add the peer to our peer list, if not already known.
                self.known_peers.add(query.peer_id)

                # Sending back peers to the requesting peer
                answer = TrackerAnswer()
                known_peers = sorted(self.known_peers)
                answer.peers.update(self.random.sample(known_peers, min(MAXIMUM_PEERS, len(known_peers))))
                query.return_mailbox.put_init(answer, TRACKER_COMM_SIZE).detach()

                comm = None
            else:
                this_actor.sleep_for(1)
        this_actor.info("Tracker is leaving")


class Connection:
    def __init__(self, peer_id):
        self.id = peer_id
        self.mailbox = Mailbox.by_name(str(peer_id))
        self.bitfield = 0
        self.peer_speed = 0.0
        self.last_unchoke = 0.0
        self.current_piece = -1
        self.am_interested = False  # Indicates if we are interested in something the peer has
        self.interested = False  # Indicates if the peer is interested in one of our pieces
        self.choked_upload = True  # Indicates if the peer is choked for the current peer
        self.choked_download = True  # Indicates if the peer has choked the current peer

    def add_speed_value(self, speed):
        self.peer_speed = self.peer_speed * 0.6 + speed * 0.4

    def has_piece(self, piece):
        return bool(self.bitfield & 1 << piece)


class Peer:
    def __init__(self, *args):
        if len(args) not in (2, 3):
            raise AssertionError("Wrong number of arguments")
        self.id = int(args[0])
        self.mailbox = Mailbox.by_name(str(self.id))
        self.random = random.Random(self.id)
        self.deadline = float(args[1])
        if self.deadline <= 0:
            raise AssertionError("Wrong deadline supplied")

        self.connected_peers = {}
        self.active_peers = {}  # active peers, used as an ordered set (values are ignored)
        self.bitfield = 0  # list of pieces the peer has
        self.bitfield_blocks = 0  # list of blocks the peer has
        if len(args) == 3 and args[2] == "1":
            self.bitfield = (1 << FILE_PIECES) - 1
            self.bitfield_blocks = (1 << (FILE_PIECES * PIECES_BLOCKS)) - 1
        self.pieces_count = [0] * FILE_PIECES  # number of peers that have each piece
        self.current_pieces = 0  # current pieces the peer is downloading
        self.begin_receive_time = 0.0  # time when the receiving communication has begun, to compute the host speed
        self.round = 0  # current round for the choking algorithm
        self.comm_received = None  # current comm

        this_actor.info(f"Hi, I'm joining the network with id {self.id}")

    def __call__(self):
        # Getting peer data from the tracker.
        if self.get_peers_from_tracker():
            this_actor.debug(f"Got {len(self.connected_peers)} peers from the tracker. "
                             f"Current status is: {self.get_status()}")
            self.begin_receive_time = Engine.clock
            self.mailbox.set_receiver(Actor.self())
            if self.has_finished():
                self.send_handshake_to_all_peers()
            else:
                self.leech()
            self.seed()
        else:
            this_actor.info("Couldn't contact the tracker.")

        this_actor.info(f"Here is my current status: {self.get_status()}")

    def get_peers_from_tracker(self):
        tracker_mailbox = Mailbox.by_name(TRACKER_MAILBOX)
        try:
            this_actor.debug("Sending a peer request to the tracker.")
            tracker_mailbox.put(TrackerQuery(self.id, self.mailbox), TRACKER_COMM_SIZE, GET_PEERS_TIMEOUT)
        except TimeoutException:
            this_actor.debug("Timeout expired when requesting peers to tracker")
            return False

        try:
            comm = self.mailbox.get_async()
            comm.wait_for(GET_PEERS_TIMEOUT)
            # Add the peers the tracker gave us to our peer list.
            for peer_id in comm.get_payload().peers:
                if peer_id != self.id and peer_id not in self.connected_peers:
                    self.connected_peers[peer_id] = Connection(peer_id)
        except TimeoutException:
            this_actor.debug("Timeout expired when requesting peers to tracker")
            return False
        return True

    def send_handshake_to_all_peers(self):
        for remote_peer in self.connected_peers.values():
            remote_peer.mailbox.put_init(Message(MessageType.HANDSHAKE, self.id, self.mailbox),
                                         MessageType.HANDSHAKE.size).detach()
            this_actor.debug(f"Sending a HANDSHAKE to {remote_peer.id}")

    def send_message(self, mailbox, msg_type, size):
        this_actor.debug(f"Sending {msg_type.name} to {mailbox.name}")
        mailbox.put_init(Message(msg_type, self.id, self.mailbox, bitfield=self.bitfield), size).detach()

    def send_bitfield(self, mailbox):
        this_actor.debug(f"Sending a BITFIELD to {mailbox.name}")
        mailbox.put_init(Message(MessageType.BITFIELD, self.id, self.mailbox, bitfield=self.bitfield),
                         MessageType.BITFIELD.size + BITFIELD_SIZE).detach()

    def send_piece(self, mailbox, piece, block_index, block_length):
        assert not self.has_not_piece(piece), "Tried to send a unavailable piece."
        this_actor.debug(f"Sending the PIECE {piece} ({block_index},{block_length}) to {mailbox.name}")
        mailbox.put_init(Message(MessageType.PIECE, self.id, self.mailbox, piece=piece, block_index=block_index,
                                 block_length=block_length), BLOCK_SIZE).detach()

    def send_have_to_all_peers(self, piece):
        this_actor.debug("Sending HAVE message to all my peers")
        for remote_peer in self.connected_peers.values():
            remote_peer.mailbox.put_init(Message(MessageType.HAVE, self.id, self.mailbox, piece=piece),
                                         MessageType.HAVE.size).detach()

    def send_request_to(self, remote_peer, piece):
        remote_peer.current_piece = piece
        assert remote_peer.has_piece(piece)
        block_index = self.get_first_missing_block_from(piece)
        if block_index != -1:
            block_length = min(BLOCKS_REQUESTED, PIECES_BLOCKS - block_index)
            this_actor.debug(f"Sending a REQUEST to {remote_peer.mailbox.name} for piece {piece} "
                             f"({block_index},{block_length})")
            remote_peer.mailbox.put_init(Message(MessageType.REQUEST, self.id, self.mailbox, piece=piece,
                                                 block_index=block_index, block_length=block_length),
                                         MessageType.REQUEST.size).detach()

    def get_status(self):
        return "".join("1" if self.bitfield & (1 << i) else "0" for i in range(FILE_PIECES))

    def has_finished(self):
        return self.bitfield == (1 << FILE_PIECES) - 1

    def has_not_piece(self, piece):
        return not self.bitfield & 1 << piece

    def remote_peer_has_missing_piece(self, remote_peer, piece):
        return self.has_not_piece(piece) and remote_peer.has_piece(piece)

    def is_not_downloading_piece(self, piece):
        """Check that a piece is not currently being downloaded by the peer."""
        return not self.current_pieces & 1 << piece

    def is_interested_by(self, remote_peer):
        """Indicates if the remote peer has a piece not stored by the local peer"""
        return bool(remote_peer.bitfield & (self.bitfield ^ ((1 << FILE_PIECES) - 1)))

    def is_interested_by_free(self, remote_peer):
        return any(self.remote_peer_has_missing_piece(remote_peer, i) and self.is_not_downloading_piece(i)
                   for i in range(FILE_PIECES))

    def update_pieces_count_from_bitfield(self, bitfield):
        for i in range(FILE_PIECES):
            if bitfield & (1 << i):
                self.pieces_count[i] += 1

    def nb_interested_peers(self):
        return sum(1 for remote_peer in self.connected_peers.values() if remote_peer.interested)

    def leech(self):
        next_choked_update = Engine.clock + UPDATE_CHOKED_INTERVAL
        this_actor.debug("Start downloading.")

        # Send a "handshake" message to all the peers it got (since it couldn't have gotten more than 50 peers)
        self.send_handshake_to_all_peers()
        this_actor.debug(f"Starting main leech loop listening on mailbox: {self.mailbox.name}")

        while Engine.clock < self.deadline and bin(self.bitfield).count("1") < FILE_PIECES:
            if self.comm_received is None:
                self.comm_received = self.mailbox.get_async()
            if self.comm_received.test():
                self.handle_message(self.comm_received.get_payload())
                self.comm_received = None
            # We don't execute the choke algorithm if we don't already have a piece
            elif Engine.clock >= next_choked_update and self.bitfield != 0:
                self.update_choked_peers()
                next_choked_update += UPDATE_CHOKED_INTERVAL
            else:
                this_actor.sleep_for(SLEEP_DURATION)
        if self.has_finished():
            this_actor.debug(f"{self.id} becomes a seeder")

    def seed(self):
        next_choked_update = Engine.clock + UPDATE_CHOKED_INTERVAL
        this_actor.debug("Start seeding.")
        # start the main seed loop
        while Engine.clock < self.deadline:
            if self.comm_received is None:
                self.comm_received = self.mailbox.get_async()
            if self.comm_received.test():
                self.handle_message(self.comm_received.get_payload())
                self.comm_received = None
            elif Engine.clock >= next_choked_update:
                self.update_choked_peers()
                # TODO: Change the choked peer algorithm when seeding.
                next_choked_update += UPDATE_CHOKED_INTERVAL
            else:
                this_actor.sleep_for(SLEEP_DURATION)

    def update_active_peers_set(self, remote_peer):
        if remote_peer.interested and not remote_peer.choked_upload:
            self.active_peers[remote_peer] = None
        else:
            self.active_peers.pop(remote_peer, None)

    def handle_message(self, message):
        this_actor.debug(f"Received a {message.type.name} message from {message.return_mailbox.name}")

        remote_peer = self.connected_peers.get(message.peer_id)
        assert remote_peer is not None or message.type == MessageType.HANDSHAKE, \
            "The impossible did happened: A not-in-our-list peer sent us a message."

        if message.type == MessageType.HANDSHAKE:
            # Check if the peer is in our connection list.
            if remote_peer is None:
                this_actor.debug(f"This peer {message.peer_id} was unknown, answer to its handshake")
                self.connected_peers[message.peer_id] = Connection(message.peer_id)
                self.send_message(message.return_mailbox, MessageType.HANDSHAKE, MessageType.HANDSHAKE.size)
            # Send our bitfield to the peer
            self.send_bitfield(message.return_mailbox)
        elif message.type == MessageType.BITFIELD:
            # Update the pieces list
            self.update_pieces_count_from_bitfield(message.bitfield)
            # Store the bitfield
            remote_peer.bitfield = message.bitfield
            assert not remote_peer.am_interested, "Should not be interested at first"
            if self.is_interested_by(remote_peer):
                remote_peer.am_interested = True
                self.send_message(message.return_mailbox, MessageType.INTERESTED, MessageType.INTERESTED.size)
        elif message.type == MessageType.INTERESTED:
            # Update the interested state of the peer.
            remote_peer.interested = True
            self.update_active_peers_set(remote_peer)
        elif message.type == MessageType.NOTINTERESTED:
            remote_peer.interested = False
            self.update_active_peers_set(remote_peer)
        elif message.type == MessageType.UNCHOKE:
            assert remote_peer.choked_download
            remote_peer.choked_download = False
            # Send requests to the peer, since it has unchoked us
            if remote_peer.am_interested:
                self.request_new_piece_to(remote_peer)
        elif message.type == MessageType.CHOKE:
            assert not remote_peer.choked_download
            remote_peer.choked_download = True
            if remote_peer.current_piece != -1:
                self.remove_current_piece(remote_peer, remote_peer.current_piece)
        elif message.type == MessageType.HAVE:
            this_actor.debug(f"\t for piece {message.piece}")
            assert 0 <= message.piece < FILE_PIECES, "Wrong HAVE message received"
            remote_peer.bitfield |= 1 << message.piece
            self.pieces_count[message.piece] += 1
            # If the piece is in our pieces, we tell the peer that we are interested.
            if not remote_peer.am_interested and self.has_not_piece(message.piece):
                remote_peer.am_interested = True
                self.send_message(message.return_mailbox, MessageType.INTERESTED, MessageType.INTERESTED.size)
                if not remote_peer.choked_download:
                    self.request_new_piece_to(remote_peer)
        elif message.type == MessageType.REQUEST:
            assert remote_peer.interested
            assert 0 <= message.piece < FILE_PIECES, "Wrong REQUEST message received"
            if not remote_peer.choked_upload:
                this_actor.debug(f"\t for piece {message.piece} "
                                 f"({message.block_index},{message.block_index + message.block_length})")
                if not self.has_not_piece(message.piece):
                    self.send_piece(message.return_mailbox, message.piece, message.block_index, message.block_length)
            else:
                this_actor.debug(f"\t for piece {message.piece} but he is choked.")
        elif message.type == MessageType.PIECE:
            this_actor.debug(f" \t for piece {message.piece} "
                             f"({message.block_index},{message.block_index + message.block_length})")
            assert not remote_peer.choked_download, "Can't received a piece if I'm choked !"
            assert 0 <= message.piece < FILE_PIECES, "Wrong piece received"
            # TODO: Execute a computation.
            if self.has_not_piece(message.piece):
                self.update_bitfield_blocks(message.piece, message.block_index, message.block_length)
                if self.has_completed_piece(message.piece):
                    # Removing the piece from our piece list
                    self.remove_current_piece(remote_peer, message.piece)
                    # Setting the fact that we have the piece
                    self.bitfield |= 1 << message.piece
                    this_actor.debug(f"My status is now {self.get_status()}")
                    # Sending the information to all the peers we are connected to
                    self.send_have_to_all_peers(message.piece)
                    # sending UNINTERESTED to peers that do not have what we want.
                    self.update_interested_after_receive()
                else:  # piece not completed
                    self.send_request_to(remote_peer, message.piece)  # ask for the next block
            else:
                this_actor.debug("However, we already have it")
                self.request_new_piece_to(remote_peer)
        # CANCEL messages are ignored

        # Update the peer speed.
        if remote_peer is not None:
            elapsed = Engine.clock - self.begin_receive_time
            # As in the C++ version, a message received at the same date as the previous one gives an infinite speed
            remote_peer.add_speed_value(1.0 / elapsed if elapsed > 0 else math.inf)
        self.begin_receive_time = Engine.clock

    def request_new_piece_to(self, remote_peer):
        """Selects the appropriate piece to download and requests it to the remote_peer"""
        piece = self.select_piece_to_download(remote_peer)
        if piece != -1:
            self.current_pieces |= 1 << piece
            self.send_request_to(remote_peer, piece)

    def remove_current_piece(self, remote_peer, current_piece):
        self.current_pieces &= ~(1 << current_piece)
        remote_peer.current_piece = -1

    def select_piece_to_download(self, remote_peer):
        """Return the piece to be downloaded from remote_peer, or -1 if there is none.

        There are two cases (as described in "Bittorrent Architecture Protocol", Ryan Toole):
        If a piece is partially downloaded, this piece will be selected prioritarily.
        If the peer has strictly less than 4 pieces, he chooses a piece at random.
        If the peer has more than pieces, he downloads the pieces that are the less replicated (rarest policy).
        If all pieces have been downloaded or requested, we select a random requested piece (endgame mode).
        """
        piece = self.partially_downloaded_piece(remote_peer)
        # strict priority policy
        if piece != -1:
            return piece

        nb_owned = bin(self.bitfield).count("1")
        # end game mode
        if bin(self.current_pieces).count("1") >= FILE_PIECES - nb_owned and self.is_interested_by(remote_peer):
            # get a random interesting piece
            interesting = [i for i in range(FILE_PIECES) if self.remote_peer_has_missing_piece(remote_peer, i)]
            assert interesting
            return self.random.choice(interesting)

        # Random first policy
        if nb_owned < 4 and self.is_interested_by_free(remote_peer):
            # get a random interesting piece
            interesting = [i for i in range(FILE_PIECES)
                           if self.remote_peer_has_missing_piece(remote_peer, i) and self.is_not_downloading_piece(i)]
            assert interesting
            return self.random.choice(interesting)

        # Rarest first policy
        available = [i for i in range(FILE_PIECES)
                     if self.remote_peer_has_missing_piece(remote_peer, i) and self.is_not_downloading_piece(i)]
        if not available:
            return -1
        # get a random rarest piece
        rarest_count = min(self.pieces_count[i] for i in available)
        return self.random.choice([i for i in available if self.pieces_count[i] == rarest_count])

    def update_choked_peers(self):
        if self.nb_interested_peers() == 0:
            return
        this_actor.debug(f"({self.id}) update_choked peers {len(self.active_peers)} active peers")
        # update the current round
        self.round = (self.round + 1) % 3
        chosen_peer = None
        # select first active peer and remove it from the set
        choked_peer = next(iter(self.active_peers), None)
        if choked_peer is not None:
            del self.active_peers[choked_peer]

        if self.has_finished():
            # If we are currently seeding, we unchoke the peer which has been unchoked the last time.
            unchoke_time = Engine.clock + 1
            for remote_peer in self.connected_peers.values():
                if remote_peer.last_unchoke < unchoke_time and remote_peer.interested and remote_peer.choked_upload:
                    unchoke_time = remote_peer.last_unchoke
                    chosen_peer = remote_peer
        elif self.round == 0:
            # Random optimistic unchoking
            peers = list(self.connected_peers.values())
            for _ in range(MAXIMUM_PEERS):
                # We choose a random peer to unchoke.
                chosen_peer = self.random.choice(peers)
                if chosen_peer.interested and chosen_peer.choked_upload:
                    break
                chosen_peer = None
        else:
            # Use the "fastest download" policy.
            fastest_speed = 0.0
            for remote_peer in self.connected_peers.values():
                if remote_peer.peer_speed > fastest_speed and remote_peer.choked_upload and remote_peer.interested:
                    fastest_speed = remote_peer.peer_speed
                    chosen_peer = remote_peer

        if chosen_peer is not None:
            this_actor.debug(f"({self.id}) update_choked peers unchoked ({chosen_peer.id}) ; "
                             f"int ({chosen_peer.interested:d}) ; choked ({chosen_peer.choked_upload:d}) ")

        if choked_peer is not chosen_peer:
            if choked_peer is not None:
                assert not choked_peer.choked_upload, "Tries to choked a choked peer"
                choked_peer.choked_upload = True
                self.update_active_peers_set(choked_peer)
                this_actor.debug(f"({self.id}) Sending a CHOKE to {choked_peer.id}")
                self.send_message(choked_peer.mailbox, MessageType.CHOKE, MessageType.CHOKE.size)
            if chosen_peer is not None:
                assert chosen_peer.choked_upload, "Tries to unchoked an unchoked peer"
                chosen_peer.choked_upload = False
                self.active_peers[chosen_peer] = None
                chosen_peer.last_unchoke = Engine.clock
                this_actor.debug(f"({self.id}) Sending a UNCHOKE to {chosen_peer.id}")
                self.update_active_peers_set(chosen_peer)
                self.send_message(chosen_peer.mailbox, MessageType.UNCHOKE, MessageType.UNCHOKE.size)

    def update_interested_after_receive(self):
        """Send "not interested" to peers that don't have any more pieces we want."""
        for remote_peer in self.connected_peers.values():
            if remote_peer.am_interested and not any(self.remote_peer_has_missing_piece(remote_peer, i)
                                                     for i in range(FILE_PIECES)):
                # no more piece to download from connection
                remote_peer.am_interested = False
                self.send_message(remote_peer.mailbox, MessageType.NOTINTERESTED, MessageType.NOTINTERESTED.size)

    def update_bitfield_blocks(self, piece, block_index, block_length):
        assert 0 <= piece <= FILE_PIECES, "Wrong piece."
        assert 0 <= block_index <= PIECES_BLOCKS, f"Wrong block : {block_index}."
        for i in range(block_index, block_index + block_length):
            self.bitfield_blocks |= 1 << (piece * PIECES_BLOCKS + i)

    def has_completed_piece(self, piece):
        return self.get_first_missing_block_from(piece) == -1

    def get_first_missing_block_from(self, piece):
        for i in range(PIECES_BLOCKS):
            if not self.bitfield_blocks & 1 << (piece * PIECES_BLOCKS + i):
                return i
        return -1

    def partially_downloaded_piece(self, remote_peer):
        """Returns a piece that is partially downloaded and stored by the remote peer if any, -1 otherwise."""
        for i in range(FILE_PIECES):
            if self.remote_peer_has_missing_piece(remote_peer, i) and self.is_not_downloading_piece(i) \
                    and self.get_first_missing_block_from(i) > 0:
                return i
        return -1


if __name__ == '__main__':
    e = Engine(sys.argv)
    if len(sys.argv) <= 2:
        raise AssertionError(f"Usage: {sys.argv[0]} platform_file deployment_file")

    e.load_platform(sys.argv[1])

    e.register_actor("tracker", Tracker)
    e.register_actor("peer", Peer)
    e.load_deployment(sys.argv[2])

    e.run()
