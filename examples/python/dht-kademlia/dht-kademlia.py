# Copyright (c) 2026. The SimGrid Team. All rights reserved.
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of the license (GNU LGPL) which comes with this package.

"""
An implementation of the Kademlia distributed hash table.

Each node joins the network through a node already in it, then answers the FIND_NODE requests of the other nodes and
periodically looks up a node, until its deadline.

Usage: dht-kademlia.py platform_file deployment_file
"""

import sys
from collections import deque
from simgrid import Engine, Mailbox, this_actor

FIND_NODE_TIMEOUT = 10.0
FIND_NODE_GLOBAL_TIMEOUT = 50.0

KADEMLIA_ALPHA = 3
BUCKET_SIZE = 20

IDENTIFIER_SIZE = 32

RANDOM_LOOKUP_INTERVAL = 100.0

MAX_STEPS = 10

JOIN_BUCKETS_QUERIES = 5

RANDOM_LOOKUP_NODE = 0


def get_id_in_prefix(id_, prefix):
    """Returns an identifier which is in a specific bucket of a routing table"""
    return 0 if prefix == 0 else (1 << (prefix - 1)) ^ id_


def get_node_prefix(id_, nb_bits):
    """Returns the prefix of an identifier.

    The prefix is the id of the bucket in which the remote identifier xor our identifier should be stored.
    """
    return 0 if id_ == 0 else nb_bits - IDENTIFIER_SIZE + id_.bit_length()


class Answer:
    """Node query answer: contains the elements closest to the id given, as (contact, distance) pairs."""

    def __init__(self, destination_id):
        self.destination_id = destination_id
        self.nodes = []

    def merge(self, source):
        """Merges the nodes of the source answer into this one. Returns the number of nodes added."""
        if self is source:
            return 0
        nb_added = 0
        for contact in source.nodes:
            if contact not in self.nodes:
                self.nodes.append(contact)
                nb_added += 1
        self.trim()
        return nb_added

    def trim(self):
        """Sorts the nodes by distance, and only keeps the BUCKET_SIZE closest ones."""
        self.nodes.sort(key=lambda contact: contact[1])
        del self.nodes[BUCKET_SIZE:]

    def destination_found(self):
        return bool(self.nodes) and self.nodes[0][1] == 0

    def add_bucket(self, bucket):
        for id_ in bucket.nodes:
            self.nodes.append((id_, id_ ^ self.destination_id))


class Bucket:
    """Routing table bucket"""

    def __init__(self, bucket_id):
        self.id = bucket_id
        self.nodes = deque()  # Nodes in the bucket, the most recently seen first


class RoutingTable:
    """Node routing table"""

    def __init__(self, node_id):
        self.id = node_id
        self.buckets = [Bucket(i) for i in range(IDENTIFIER_SIZE + 1)]

    def find_bucket(self, id_):
        """Returns the bucket in which the identifier would be."""
        prefix = get_node_prefix(self.id ^ id_, IDENTIFIER_SIZE)
        assert prefix <= IDENTIFIER_SIZE, "Tried to return a  bucket that doesn't exist."
        return self.buckets[prefix]


class Message:
    def __init__(self, sender_id, destination_id, answer_to, answer=None):
        self.sender_id = sender_id  # Id of the guy who sent the message
        self.destination_id = destination_id  # Id we are trying to find, if needed.
        self.answer = answer  # Answer to the request made, if needed.
        self.answer_to = answer_to  # mailbox to send the answer to (if not an answer).
        self.issuer_host_name = this_actor.get_host().name  # used for logging


class Node:
    def __init__(self, node_id):
        self.id = node_id
        self.table = RoutingTable(node_id)
        self.find_node_success = 0  # Number of find_node which have succeeded.
        self.find_node_failed = 0  # Number of find_node which have failed.
        self.receive_comm = None

    def receive(self, mailbox):
        """Try to asynchronously get a new message from given mailbox. Return None if none available."""
        if self.receive_comm is None:
            self.receive_comm = mailbox.get_async()
        if not self.receive_comm.test():
            return None
        message = self.receive_comm.get_payload()
        self.receive_comm = None
        return message

    def join(self, known_id):
        """Tries to join the network, knowing the id of a node already in the network."""
        got_answer = False

        # Add the guy we know to our routing table and ourselves.
        self.routing_table_update(self.id)
        self.routing_table_update(known_id)

        # First step: Send a "FIND_NODE" request to the node we know
        self.send_find_node(known_id, self.id)

        mailbox = Mailbox.by_name(str(self.id))
        while not got_answer:
            msg = self.receive(mailbox)
            if msg is not None:
                this_actor.debug("Received an answer from the node I know.")
                got_answer = True
                # retrieve the node list and ping them.
                if msg.answer is not None:
                    for contact, _ in msg.answer.nodes:
                        self.routing_table_update(contact)
                else:
                    self.handle_find_node(msg)
            else:
                this_actor.sleep_for(1)

        # Second step: Send a FIND_NODE to a random node in buckets
        bucket_id = self.table.find_bucket(known_id).id
        assert bucket_id <= IDENTIFIER_SIZE
        i = 0
        while (bucket_id > i or bucket_id + i <= IDENTIFIER_SIZE) and i < JOIN_BUCKETS_QUERIES:
            if bucket_id > i:
                self.find_node(get_id_in_prefix(self.id, bucket_id - i), False)
            if bucket_id + i <= IDENTIFIER_SIZE:
                self.find_node(get_id_in_prefix(self.id, bucket_id + i), False)
            i += 1
        return got_answer

    def send_find_node(self, id_, destination):
        """Sends a "FIND_NODE" request to the node id_, asking it for the nodes closest to destination."""
        Mailbox.by_name(str(id_)).put_init(Message(self.id, destination, Mailbox.by_name(str(self.id))), 1).detach()
        this_actor.verbose(f"Asking {id_} for its closest nodes")

    def send_find_node_to_best(self, node_list):
        """Sends a "FIND_NODE" request to the best KADEMLIA_ALPHA nodes of node_list, asking them for their best nodes.

        Returns the number of nodes of node_list that were considered.
        """
        i = 0
        j = 0
        for node_to_query, _ in node_list.nodes:
            # We need to have at most "KADEMLIA_ALPHA" requests each time, according to the protocol
            if node_to_query != self.id:  # No need to query ourselves
                self.send_find_node(node_to_query, node_list.destination_id)
                j += 1
            i += 1
            if j == KADEMLIA_ALPHA:
                break
        return i

    def routing_table_update(self, id_):
        """Updates/Puts the node id_ unsigned into our routing table"""
        # retrieval of the bucket in which the should be
        bucket = self.table.find_bucket(id_)
        if id_ not in bucket.nodes:
            # We check if the bucket is full or not. If it is, we evict an old element
            if len(bucket.nodes) >= BUCKET_SIZE:
                bucket.nodes.pop()
            bucket.nodes.appendleft(id_)
            this_actor.verbose(f"I'm adding to my routing table {id_:08x}")
        else:
            # We push the element to the front
            bucket.nodes.remove(id_)
            bucket.nodes.appendleft(id_)
            this_actor.verbose(f"I'm updating {id_:08x}")

    def find_closest(self, destination_id):
        """Returns an answer containing the BUCKET_SIZE nodes we know that are the closest to destination_id."""
        answer = Answer(destination_id)
        # We find the corresponding bucket for the id
        bucket_id = self.table.find_bucket(destination_id).id
        assert bucket_id <= IDENTIFIER_SIZE, "Bucket found has a wrong identifier"
        # So, we copy the contents of the bucket into our answer
        answer.add_bucket(self.table.buckets[bucket_id])

        # However, if we don't have enough elements in our bucket, we NEED to include at least "BUCKET_SIZE" elements
        # (if, of course, we know at least "BUCKET_SIZE" elements). So we're going to look into the other buckets.
        i = 1
        while len(answer.nodes) < BUCKET_SIZE and (bucket_id - i > 0 or bucket_id + i < IDENTIFIER_SIZE):
            # We check the previous buckets
            if bucket_id - i >= 0:
                answer.add_bucket(self.table.buckets[bucket_id - i])
            # We check the next buckets
            if bucket_id + i <= IDENTIFIER_SIZE:
                answer.add_bucket(self.table.buckets[bucket_id + i])
            i += 1
        # We trim the array to have only BUCKET_SIZE or less elements
        answer.trim()
        return answer

    def find_node(self, id_to_find, count_in_stats):
        """Send a request to find a node in the node routing table. Returns whether it was found."""
        global_timeout = Engine.clock + FIND_NODE_GLOBAL_TIMEOUT
        steps = 0

        # First we build a list of who we already know
        node_list = self.find_closest(id_to_find)
        this_actor.debug(f"Doing a FIND_NODE on {id_to_find:08x}")
        # Ask the nodes on our list if they have information about the node we are trying to find
        while True:
            answers = 0
            queries = self.send_find_node_to_best(node_list)
            nodes_added = 0
            timeout = Engine.clock + FIND_NODE_TIMEOUT
            steps += 1
            time_beginreceive = Engine.clock

            mailbox = Mailbox.by_name(str(self.id))
            while True:
                msg = self.receive(mailbox)
                if msg is not None:
                    # Check if what we have received is what we are looking for.
                    if msg.answer is not None and msg.answer.destination_id == id_to_find:
                        self.routing_table_update(msg.sender_id)
                        # Handle the answer
                        for contact, _ in node_list.nodes:
                            self.routing_table_update(contact)
                        answers += 1

                        nodes_added = node_list.merge(msg.answer)
                        this_actor.debug(f"Received an answer from {msg.answer_to.name} ({msg.issuer_host_name}) "
                                         f"with {len(msg.answer.nodes)} nodes on it")
                    else:
                        if msg.answer is not None:
                            self.routing_table_update(msg.sender_id)
                            this_actor.debug("Received a wrong answer for a FIND_NODE")
                        else:
                            self.handle_find_node(msg)
                        # Update the timeout if we didn't have our answer
                        timeout += Engine.clock - time_beginreceive
                        time_beginreceive = Engine.clock
                else:
                    this_actor.sleep_for(1)
                if not (Engine.clock < timeout and answers < queries):
                    break

            destination_found = node_list.destination_found()
            if not (not destination_found and (nodes_added > 0 or answers == 0) and Engine.clock < global_timeout
                    and steps < MAX_STEPS):
                break

        if destination_found:
            if count_in_stats:
                self.find_node_success += 1
            if queries > 4:
                this_actor.verbose(f"FIND_NODE on {id_to_find:08x} success in {steps} steps")
            self.routing_table_update(id_to_find)
        elif count_in_stats:
            self.find_node_failed += 1
            this_actor.verbose(f"{id_to_find:08x} not found in {steps} steps")
        return destination_found

    def random_lookup(self):
        """Does a pseudo-random lookup for someone in the system"""
        id_to_look = RANDOM_LOOKUP_NODE  # Totally random.
        # TODO: Use some pseudo-random generator.
        this_actor.debug("I'm doing a random lookup")
        self.find_node(id_to_look, True)

    def handle_find_node(self, msg):
        """Handles the answer to an incoming "find_node" message"""
        self.routing_table_update(msg.sender_id)
        this_actor.verbose(f"Received a FIND_NODE from {msg.answer_to.name} ({msg.issuer_host_name}), "
                           f"he's trying to find {msg.destination_id:08x}")
        # Building and sending the answer to the request
        answer = Message(self.id, msg.destination_id, Mailbox.by_name(str(self.id)),
                         self.find_closest(msg.destination_id))
        msg.answer_to.put_init(answer, 1).detach()

    def display_success_rate(self):
        this_actor.info(f"{self.find_node_success}/{self.find_node_success + self.find_node_failed} "
                        "FIND_NODE have succeeded")


def node(*args):
    """Node function.

    Its arguments are its node ID, the ID of the node it knows in the system (if any), and the date at which it leaves
    the system.
    """
    join_success = True
    if len(args) not in (2, 3):
        raise AssertionError("Wrong number of arguments")
    # Node initialization
    me = Node(int(args[0], 0))

    if len(args) == 3:
        this_actor.info(f"Hi, I'm going to join the network with id {me.id}")
        join_success = me.join(int(args[1], 0))
        deadline = float(args[2])
    else:
        deadline = float(args[1])
        this_actor.info(f"Hi, I'm going to create the network with id {me.id}")
        me.routing_table_update(me.id)

    if join_success:
        this_actor.verbose(f"Ok, I'm joining the network with id {me.id}")
        # We start the main loop
        next_lookup_time = Engine.clock + RANDOM_LOOKUP_INTERVAL

        this_actor.verbose("Main loop start")

        mailbox = Mailbox.by_name(str(me.id))

        while Engine.clock < deadline:
            msg = me.receive(mailbox)
            if msg is not None:
                # There has been a message, we need to handle it !
                me.handle_find_node(msg)
            # We search for a pseudo random node
            elif Engine.clock >= next_lookup_time:
                me.random_lookup()
                next_lookup_time += RANDOM_LOOKUP_INTERVAL
            else:
                # Didn't get a message: sleep for a while...
                this_actor.sleep_for(1)
    else:
        this_actor.info("I couldn't join the network :(")
    this_actor.debug("I'm leaving the network")
    me.display_success_rate()


if __name__ == '__main__':
    e = Engine(sys.argv)
    if len(sys.argv) <= 2:
        raise AssertionError(f"Usage: {sys.argv[0]} platform_file deployment_file\n"
                             f"\tExample: {sys.argv[0]} cluster_backbone.xml dht-kademlia_d.xml\n")

    e.load_platform(sys.argv[1])
    e.register_actor("node", node)
    e.load_deployment(sys.argv[2])

    e.run()

    this_actor.info(f"Simulated time: {e.clock:g}")
