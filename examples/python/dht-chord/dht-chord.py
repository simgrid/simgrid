# Copyright (c) 2026. The SimGrid Team. All rights reserved.
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of the license (GNU LGPL) which comes with this package.

"""
An implementation of the Chord distributed hash table.

Each node joins the ring through a node already in it, then periodically stabilizes the ring, fixes its finger table,
checks that its predecessor is alive, and looks up random identifiers, until it leaves the ring.

Usage: dht-chord.py [-nb_bits=n] [-timeout=t] platform_file deployment_file
"""

import random
import sys
from enum import Enum, auto
from simgrid import Engine, Mailbox, TimeoutException, this_actor

MAX_SIMULATION_TIME = 1000
PERIODIC_STABILIZE_DELAY = 20
PERIODIC_FIX_FINGERS_DELAY = 120
PERIODIC_CHECK_PREDECESSOR_DELAY = 120
PERIODIC_LOOKUP_DELAY = 10
SLEEP_DELAY = 4.9999


class MessageType(Enum):
    """Types of messages exchanged between nodes."""
    FIND_SUCCESSOR = auto()
    FIND_SUCCESSOR_ANSWER = auto()
    GET_PREDECESSOR = auto()
    GET_PREDECESSOR_ANSWER = auto()
    NOTIFY = auto()
    SUCCESSOR_LEAVING = auto()
    PREDECESSOR_LEAVING = auto()
    PREDECESSOR_ALIVE = auto()
    PREDECESSOR_ALIVE_ANSWER = auto()


class ChordMessage:
    def __init__(self, msg_type, request_id=-1, answer_to=None):
        self.type = msg_type
        self.issuer_host_name = this_actor.get_host().name  # used for logging
        self.request_id = request_id  # id (used by some types of messages)
        self.answer_id = -1  # answer (used by some types of messages)
        self.answer_to = answer_to  # mailbox to send an answer to (if any)


def get_with_timeout(mailbox, timeout):
    """Receive a message from the mailbox, or raise TimeoutException (and cancel the reception) after timeout."""
    comm = mailbox.get_async()
    try:
        comm.wait_for(timeout)
    except TimeoutException:
        comm.cancel()
        raise
    return comm.get_payload()


class Node:
    # Global parameters of the simulation, set from the command line
    nb_bits = 24
    nb_keys = 1 << 24
    timeout = 50

    def __init__(self, *args):
        if len(args) not in (2, 4):
            raise AssertionError("Wrong number of arguments for this node")

        # initialize my node
        self.id = int(args[0])
        this_actor.debug(f"Initialize node with id: {self.id}")
        self.random = random.Random(self.id)
        self.mailbox = Mailbox.by_name(str(self.id))
        self.next_finger_to_fix = 0  # index of the next finger to fix in fix_fingers()
        self.fingers = [self.id] * Node.nb_bits  # finger table (fingers[0] is my successor)
        self.pred_id = -1  # predecessor id
        self.joined = False

        if len(args) == 2:  # first ring
            self.known_id = -1
            self.deadline = float(args[1])
            self.start_time = Engine.clock
            this_actor.debug("Create a new Chord ring...")
        else:
            self.known_id = int(args[1])
            self.start_time = float(args[2])
            self.deadline = float(args[3])
            this_actor.debug(f"Hey! Let's join the system in {self.start_time:f} seconds "
                             f"(shall leave at time {self.start_time + self.deadline:f})")

    @staticmethod
    def is_in_interval(id_, start, end):
        """Returns whether an id belongs to the interval [start, end].

        The parameters are normalized to make sure they are between 0 and nb_keys - 1.
        1 belongs to [62, 3]
        1 does not belong to [3, 62]
        63 belongs to [62, 3]
        63 does not belong to [3, 62]
        24 belongs to [21, 29]
        24 does not belong to [29, 21]
        """
        i = id_ % Node.nb_keys
        s = start % Node.nb_keys
        e = end % Node.nb_keys

        # make sure end >= start and id >= start
        if e < s:
            e += Node.nb_keys
        if i < s:
            i += Node.nb_keys
        return i <= e

    def join(self, known_id):
        """Makes the current node join the ring, knowing the id of a node already in the ring"""
        this_actor.info(f"Joining the ring with id {self.id}, knowing node {known_id}")
        self.set_predecessor(-1)  # no predecessor (yet)

        successor_id = self.remote_find_successor(known_id, self.id)
        if successor_id == -1:
            this_actor.info("Cannot join the ring.")
        else:
            self.set_finger(0, successor_id)
            self.print_finger_table()
            self.joined = True

    def leave(self):
        """Makes the current node quit the system"""
        this_actor.info("Well Guys! I Think it's time for me to leave ;)")
        self.notify_and_quit()
        self.joined = False

    def notify_and_quit(self):
        """Notifies the successor and the predecessor of the current node before leaving"""
        # send the PREDECESSOR_LEAVING to our successor
        this_actor.debug(f"Sending a 'PREDECESSOR_LEAVING' to my successor {self.fingers[0]}")
        try:
            Mailbox.by_name(str(self.fingers[0])).put(
                ChordMessage(MessageType.PREDECESSOR_LEAVING, self.pred_id, self.mailbox), 10, Node.timeout)
        except TimeoutException:
            this_actor.debug(f"Timeout expired when sending a 'PREDECESSOR_LEAVING' to my successor {self.fingers[0]}")

        if self.pred_id not in (-1, self.id):
            # send the SUCCESSOR_LEAVING to our predecessor (only if I have one that is not me)
            this_actor.debug(f"Sending a 'SUCCESSOR_LEAVING' to my predecessor {self.pred_id}")
            try:
                Mailbox.by_name(str(self.pred_id)).put(
                    ChordMessage(MessageType.SUCCESSOR_LEAVING, self.fingers[0], self.mailbox), 10, Node.timeout)
            except TimeoutException:
                this_actor.debug(f"Timeout expired when sending a 'SUCCESSOR_LEAVING' to my predecessor {self.pred_id}")

    def random_lookup(self):
        """Performs a find successor request to a random id"""
        res = self.id
        random_id = self.random.choice(self.fingers)
        this_actor.debug(f"Making a lookup request for id {random_id}")
        if random_id != self.id:
            res = self.find_successor(random_id)
        this_actor.debug(f"The successor of node {random_id} is {res}")

    def set_finger(self, finger_index, id_):
        """Sets a finger of the current node."""
        if id_ != self.fingers[finger_index]:
            self.fingers[finger_index] = id_
            this_actor.verbose(f"My new finger #{finger_index} is {id_}")

    def set_predecessor(self, predecessor_id):
        """Sets the predecessor of the current node, or unsets it if predecessor_id is -1."""
        if predecessor_id != self.pred_id:
            self.pred_id = predecessor_id
            this_actor.verbose(f"My new predecessor is {predecessor_id}")

    def fix_fingers(self):
        """Refreshes the finger table of the current node (called periodically)"""
        this_actor.debug("Fixing fingers")
        id_ = self.find_successor(self.id + (1 << self.next_finger_to_fix))
        if id_ != -1:
            if id_ != self.fingers[self.next_finger_to_fix]:
                self.set_finger(self.next_finger_to_fix, id_)
                self.print_finger_table()
            self.next_finger_to_fix = (self.next_finger_to_fix + 1) % Node.nb_bits

    def print_finger_table(self):
        """Displays the finger table of a node."""
        this_actor.verbose("My finger table:")
        this_actor.verbose("Start | Succ")
        for i in range(Node.nb_bits):
            this_actor.verbose(f" {(self.id + (1 << i)) % Node.nb_keys:3d}  | {self.fingers[i]:3d}")
        this_actor.verbose(f"Predecessor: {self.pred_id}")

    def check_predecessor(self):
        """Checks whether the predecessor has failed (called periodically)"""
        this_actor.debug("Checking whether my predecessor is alive")
        if self.pred_id == -1:
            return

        mailbox = Mailbox.by_name(str(self.pred_id))
        return_mailbox = Mailbox.by_name(f"{self.id}_is_alive")

        this_actor.debug(f"Sending a 'Predecessor Alive' request to my predecessor {self.pred_id}")
        try:
            mailbox.put(ChordMessage(MessageType.PREDECESSOR_ALIVE, self.pred_id, return_mailbox), 10, Node.timeout)
        except TimeoutException:
            this_actor.debug(f"Failed to send the 'Predecessor Alive' request to {self.pred_id}")
            return

        # receive the answer
        this_actor.debug(f"Sent 'Predecessor Alive' request to {self.pred_id}, waiting for the answer on my mailbox "
                         f"'{return_mailbox.name}'")
        try:
            get_with_timeout(return_mailbox, Node.timeout)
            this_actor.debug(f"Received the answer to my 'Predecessor Alive': my predecessor {self.pred_id} is alive")
        except TimeoutException:
            this_actor.debug("Failed to receive the answer to my 'Predecessor Alive' request")
            self.pred_id = -1

    def remote_get_predecessor(self, ask_to):
        """Asks its predecessor to a remote node.

        Returns the id of its predecessor node, or -1 if the request failed (or if the node does not know its
        predecessor)
        """
        mailbox = Mailbox.by_name(str(ask_to))
        return_mailbox = Mailbox.by_name(f"{self.id}_pred")

        # send a "Get Predecessor" request to ask_to_id
        this_actor.debug(f"Sending a 'Get Predecessor' request to {ask_to}")
        try:
            mailbox.put(ChordMessage(MessageType.GET_PREDECESSOR, self.id, return_mailbox), 10, Node.timeout)
        except TimeoutException:
            this_actor.debug(f"Failed to send the 'Get Predecessor' request to {ask_to}")
            return -1

        # receive the answer
        this_actor.debug(f"Sent 'Get Predecessor' request to {ask_to}, waiting for the answer on my mailbox "
                         f"'{return_mailbox.name}'")
        try:
            answer = get_with_timeout(return_mailbox, Node.timeout)
            this_actor.debug(f"Received the answer to my 'Get Predecessor' request: the predecessor of node {ask_to} "
                             f"is {answer.answer_id}")
            return answer.answer_id
        except TimeoutException:
            this_actor.debug("Failed to receive the answer to my 'Get Predecessor' request")
            return -1

    def closest_preceding_finger(self, id_):
        """Returns the closest preceding finger of an id with respect to the finger table of the current node."""
        for finger in reversed(self.fingers):
            if Node.is_in_interval(finger, self.id + 1, id_ - 1):
                return finger
        return self.id

    def find_successor(self, id_):
        """Makes the current node find the successor node of an id. Returns -1 if the request failed."""
        # is my successor the successor?
        if Node.is_in_interval(id_, self.id + 1, self.fingers[0]):
            return self.fingers[0]

        # otherwise, ask the closest preceding finger in my table
        return self.remote_find_successor(self.closest_preceding_finger(id_), id_)

    def remote_find_successor(self, ask_to, id_):
        mailbox = Mailbox.by_name(str(ask_to))
        return_mailbox = Mailbox.by_name(f"{self.id}_succ")

        # send a "Find Successor" request to ask_to_id
        this_actor.debug(f"Sending a 'Find Successor' request to {ask_to} for id {id_}")
        try:
            mailbox.put(ChordMessage(MessageType.FIND_SUCCESSOR, self.id, return_mailbox), 10, Node.timeout)
        except TimeoutException:
            this_actor.debug(f"Failed to send the 'Find Successor' request to {ask_to} for id {self.id}")
            return -1

        # receive the answer
        this_actor.debug(f"Sent a 'Find Successor' request to {ask_to} for key {id_}, waiting for the answer")
        try:
            answer = get_with_timeout(return_mailbox, Node.timeout)
            this_actor.debug(f"Received the answer to my 'Find Successor' request for id {answer.request_id}: "
                             f"the successor of key {self.id} is {answer.answer_id}")
            return answer.answer_id
        except TimeoutException:
            this_actor.debug("Failed to receive the answer to my 'Find Successor' request")
            return -1

    def notify(self, predecessor_candidate_id):
        """Notifies the current node that its predecessor may have changed."""
        if self.pred_id == -1 or Node.is_in_interval(predecessor_candidate_id, self.pred_id + 1, self.id - 1):
            self.set_predecessor(predecessor_candidate_id)
            self.print_finger_table()
        else:
            this_actor.debug(f"I don't have to change my predecessor to {predecessor_candidate_id}")

    def remote_notify(self, notify_id, predecessor_candidate_id):
        """Notifies a remote node that its predecessor may have changed."""
        # send a "Notify" request to notify_id
        this_actor.debug(f"Sending a 'Notify' request to {notify_id}")
        Mailbox.by_name(str(notify_id)).put_init(ChordMessage(MessageType.NOTIFY, predecessor_candidate_id),
                                                 10).detach()

    def stabilize(self):
        """This function is called periodically. It checks the immediate successor of the current node."""
        this_actor.debug("Stabilizing node")

        # get the predecessor of my immediate successor
        candidate_id = self.pred_id
        successor_id = self.fingers[0]
        if successor_id != self.id:
            candidate_id = self.remote_get_predecessor(successor_id)

        # this node is a candidate to become my new successor
        if candidate_id != -1 and Node.is_in_interval(candidate_id, self.id + 1, successor_id - 1):
            self.set_finger(0, candidate_id)
        if successor_id != self.id:
            self.remote_notify(successor_id, self.id)

    def handle_message(self, message):
        """This function is called when a node receives a message."""
        if message.type == MessageType.FIND_SUCCESSOR:
            this_actor.debug(f"Received a 'Find Successor' request from {message.issuer_host_name} "
                             f"for id {message.request_id}")
            # is my successor the successor?
            if Node.is_in_interval(message.request_id, self.id + 1, self.fingers[0]):
                message.type = MessageType.FIND_SUCCESSOR_ANSWER
                message.answer_id = self.fingers[0]
                this_actor.debug(f"Sending back a 'Find Successor Answer' to {message.issuer_host_name} "
                                 f"(mailbox {message.answer_to.name}): the successor of {message.request_id} "
                                 f"is {message.answer_id}")
                message.answer_to.put_init(message, 10).detach()
            else:
                # otherwise, forward the request to the closest preceding finger in my table
                closest = self.closest_preceding_finger(message.request_id)
                this_actor.debug(f"Forwarding the 'Find Successor' request for id {message.request_id} "
                                 f"to my closest preceding finger {closest}")
                Mailbox.by_name(str(closest)).put_init(message, 10).detach()

        elif message.type == MessageType.GET_PREDECESSOR:
            this_actor.debug(f"Receiving a 'Get Predecessor' request from {message.issuer_host_name}")
            message.type = MessageType.GET_PREDECESSOR_ANSWER
            message.answer_id = self.pred_id
            this_actor.debug(f"Sending back a 'Get Predecessor Answer' to {message.issuer_host_name} via mailbox "
                             f"'{message.answer_to.name}': my predecessor is {message.answer_id}")
            message.answer_to.put_init(message, 10).detach()

        elif message.type == MessageType.NOTIFY:
            # someone is telling me that he may be my new predecessor
            this_actor.debug(f"Receiving a 'Notify' request from {message.issuer_host_name}")
            self.notify(message.request_id)

        elif message.type == MessageType.PREDECESSOR_LEAVING:
            # my predecessor is about to quit
            this_actor.debug(f"Receiving a 'Predecessor Leaving' message from {message.issuer_host_name}")
            # modify my predecessor
            self.set_predecessor(message.request_id)
            # TODO: notify my new predecessor, and send a notify_predecessors

        elif message.type == MessageType.SUCCESSOR_LEAVING:
            # my successor is about to quit
            this_actor.debug(f"Receiving a 'Successor Leaving' message from {message.issuer_host_name}")
            # modify my successor FIXME : this should be implicit ?
            self.set_finger(0, message.request_id)
            # TODO: notify my new successor, and update my table & predecessors table

        elif message.type == MessageType.PREDECESSOR_ALIVE:
            this_actor.debug(f"Receiving a 'Predecessor Alive' request from {message.issuer_host_name}")
            message.type = MessageType.PREDECESSOR_ALIVE_ANSWER
            this_actor.debug(f"Sending back a 'Predecessor Alive Answer' to {message.issuer_host_name} "
                             f"(mailbox {message.answer_to.name})")
            message.answer_to.put_init(message, 10).detach()

        else:
            this_actor.debug(f"Ignoring unexpected message: {message.type.name} from {message.issuer_host_name}")

    def __call__(self):
        this_actor.sleep_for(self.start_time)
        if self.known_id == -1:
            self.set_predecessor(-1)  # -1 means that I have no predecessor
            self.print_finger_table()
            self.joined = True
        else:
            self.join(self.known_id)

        if not self.joined:
            return
        now = Engine.clock
        next_stabilize_date = self.start_time + PERIODIC_STABILIZE_DELAY
        next_fix_fingers_date = self.start_time + PERIODIC_FIX_FINGERS_DELAY
        next_check_predecessor_date = self.start_time + PERIODIC_CHECK_PREDECESSOR_DELAY
        next_lookup_date = self.start_time + PERIODIC_LOOKUP_DELAY
        comm_receive = None
        while now < min(self.start_time + self.deadline, MAX_SIMULATION_TIME):
            if comm_receive is None:
                comm_receive = self.mailbox.get_async()
            comm_completed = True
            try:
                comm_completed = comm_receive.test()
            except TimeoutException:
                this_actor.debug("Caught a timeout, go ahead.")

            if comm_completed:
                message = comm_receive.get_payload()
                if message is not None:
                    self.handle_message(message)
                comm_receive = None
            # no task was received: make some periodic calls
            elif now >= next_stabilize_date:
                self.stabilize()
                next_stabilize_date = Engine.clock + PERIODIC_STABILIZE_DELAY
            elif now >= next_fix_fingers_date:
                self.fix_fingers()
                next_fix_fingers_date = Engine.clock + PERIODIC_FIX_FINGERS_DELAY
            elif now >= next_check_predecessor_date:
                self.check_predecessor()
                next_check_predecessor_date = Engine.clock + PERIODIC_CHECK_PREDECESSOR_DELAY
            elif now >= next_lookup_date:
                self.random_lookup()
                next_lookup_date = Engine.clock + PERIODIC_LOOKUP_DELAY
            else:
                # nothing to do: sleep for a while
                this_actor.sleep_for(SLEEP_DELAY)

            now = Engine.clock

        if comm_receive is not None:
            try:
                if not comm_receive.test():
                    comm_receive.cancel()
            except TimeoutException:
                this_actor.debug("Caught a timeout for last message, nevermind.")
        # leave the ring
        self.leave()


if __name__ == '__main__':
    e = Engine(sys.argv)
    # The SimGrid options (--cfg, --log) remain in sys.argv, so we ignore them here.
    args = [arg for arg in sys.argv[1:] if not arg.startswith("--")]
    if len(args) < 2:
        raise AssertionError(f"Usage: {sys.argv[0]} [-nb_bits=n] [-timeout=t] platform_file deployment_file\n"
                             f"\tExample: {sys.argv[0]} ../platforms/cluster_backbone.xml ./dht-chord_d.xml\n")
    *options, platform_file, deployment_file = args
    for option in options:
        if option.startswith("-nb_bits="):
            Node.nb_bits = int(option.split("=", 1)[1])
            this_actor.debug(f"Set nb_bits to {Node.nb_bits}")
        elif option.startswith("-timeout="):
            Node.timeout = int(option.split("=", 1)[1])
            this_actor.debug(f"Set timeout to {Node.timeout}")
        else:
            raise AssertionError(f"Invalid chord option '{option}'")
    Node.nb_keys = 1 << Node.nb_bits
    this_actor.debug(f"Sets nb_keys to {Node.nb_keys}")

    e.load_platform(platform_file)

    e.register_actor("node", Node)
    e.load_deployment(deployment_file)

    e.run()

    this_actor.info(f"Simulated time: {e.clock:g}")
