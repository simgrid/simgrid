.. _S4U_doc:

The S4U Interface
#################

.. raw:: html

   <object id="TOC" data="graphical-toc.svg" type="image/svg+xml"></object>
   <script>
   window.onload=function() { // Wait for the SVG to be loaded before changing it
     var elem=document.querySelector("#TOC").contentDocument.getElementById("ActorBox")
     elem.style="opacity:0.93999999;fill:#ff0000;fill-opacity:0.1;stroke:#000000;stroke-width:0.35277778;stroke-linecap:round;stroke-linejoin:round;stroke-miterlimit:4;stroke-dasharray:none;stroke-dashoffset:0;stroke-opacity:1";
   }
   </script>
   <br/>
   <br/>

The S4U interface (SimGrid for you) mixes the full power of SimGrid with the full power of C++. This is the preferred interface
to describe abstract algorithms in the domains of Cloud, P2P, HPC, IoT, and similar settings. 

See the :ref:`usecase_simalgo` tutorial for an hands-on introduction.

S4U is the main interface of SimGrid for algorithms. It is considered as stable but may still evolve slightly between releases.
When this happens, compiling your code will produce deprecation warnings for 4 releases (at least one year) before the removal
of the old symbols.

.. _S4U_main_concepts:

Main Concepts
*************

A typical SimGrid simulation is composed of several |API_s4u_Actors|_, that
execute user-provided functions. The actors have to explicitly use the
S4U interface to express their :ref:`computation <API_s4u_Exec>`,
:ref:`communication <API_s4u_Comm>`, :ref:`disk usage <API_s4u_Io>`,
and other |API_s4u_Activities|_, so that they get reflected within the
simulator. These activities take place on resources such as |API_s4u_Hosts|_,
|API_s4u_Links|_, and |API_s4u_Disks|_. SimGrid predicts the time taken by each
activity and orchestrates the actors accordingly, waiting for the
completion of these activities.


When **communicating**, data is not directly sent to other actors but
posted onto a |API_s4u_Mailbox|_ that serves as a rendezvous point between
communicating actors. This means that you don't need to know who you
are talking to, you just put your communication `Put` request in a
mailbox, and it will be matched with a complementary `Get`
request.  Alternatively, actors can interact through **classical
synchronization mechanisms** such as |API_s4u_Barrier|_, |API_s4u_Semaphore|_,
|API_s4u_Mutex|_, and |API_s4u_ConditionVariable|_.

Each actor is located on a simulated |API_s4u_Host|_. Each host is located
in a |API_s4u_NetZone|_, that knows the networking path between one
resource to another. Each NetZone is included in another one, forming
a tree of NetZones which root zone contains the whole platform. The
actors can also be located on a |API_s4U_VirtualMachine|_ that may
restrict the activities it contains to a limited amount of cores.
Virtual machines can also be migrated between hosts.

The :ref:`simgrid::s4u::this_actor <API_s4u_this_actor>` namespace
provides many helper functions to simplify the code of actors.

.. rst-class:: compact-list

   - **Simulation Elements**

      - :ref:`class Actor <API_s4u_Actor>`: Active entities executing your application.
      - :ref:`class Engine <API_s4u_Engine>`: Simulation engine (singleton).
      - :ref:`class Mailbox <API_s4u_Mailbox>`: Communication rendezvous, with which actors meet each other.
      - :ref:`class MessageQueue <API_s4u_MessageQueue>`: Rendezvous for the exchange of messages without network
        communication.

   - **Resources**

      - :ref:`class Disk <API_s4u_Disk>`: Resource on which actors can write and read data.
      - :ref:`class Host <API_s4u_Host>`: Actor location, providing computational power.
      - :ref:`class Link <API_s4u_Link>`: Interconnecting hosts.
      - :ref:`class NetZone <API_s4u_NetZone>`: Sub-region of the platform, containing resources (Hosts, Links, etc).
      - :ref:`class VirtualMachine <API_s4u_VirtualMachine>`: Execution containers that can be moved between Hosts.

   - **Activities** (:ref:`class Activity <API_s4u_Activity>`): The things that actors can do on resources.

      - :ref:`class Comm <API_s4u_Comm>`: Communication activity, started on Mailboxes and consuming links.
      - :ref:`class Exec <API_s4u_Exec>`: Computation activity, started on Host and consuming CPU resources.
      - :ref:`class Io <API_s4u_Io>`: I/O activity, started on and consuming disks.
      - :ref:`class Mess <API_s4u_Mess>`: Message activity, started on MessageQueues and consuming no resource.
      - :ref:`class ActivitySet <API_s4u_ActivitySet>`: Bag of activities, to wait for any of the set, or all of them.

   - **Synchronization Objects**: Classical IPC that actors can use

      - :ref:`class Barrier <API_s4u_Barrier>`
      - :ref:`class ConditionVariable <API_s4u_ConditionVariable>`
      - :ref:`class Mutex <API_s4u_Mutex>`
      - :ref:`class Semaphore <API_s4u_Semaphore>`

.. |API_s4u_Actors| replace:: **Actors**
.. _API_s4u_Actors: #api-s4u-actor

.. |API_s4u_Activities| replace:: **Activities**
.. _API_s4u_Activities: #api-s4u-activity

.. |API_s4u_Tasks_link| replace:: **Tasks**
.. _API_s4u_Tasks_link: #api-s4u-task

.. |API_s4u_Hosts| replace:: **Hosts**
.. _API_s4u_Hosts: #api-s4u-host

.. |API_s4u_Links| replace:: **Links**
.. _API_s4u_Links: #api-s4u-link

.. |API_s4u_Disks| replace:: **Disks**
.. _API_s4u_Disks: #api-s4u-disk

.. |API_s4u_VirtualMachine| replace:: **VirtualMachines**

.. |API_s4u_Host| replace:: **Host**

.. |API_s4u_Mailbox| replace:: **Mailbox**

.. |API_s4u_Mailboxes| replace:: **Mailboxes**
.. _API_s4u_Mailboxes: #s4u-mailbox

.. |API_s4u_NetZone| replace:: **NetZone**

.. |API_s4u_Barrier| replace:: **Barrier**

.. |API_s4u_Semaphore| replace:: **Semaphore**

.. |API_s4u_ConditionVariable| replace:: **ConditionVariable**

.. |API_s4u_Mutex| replace:: **Mutex**

.. _s4u_Activities:

Activities
**********

Activities represent the actions that consume a resource, such as a
:ref:`Comm <API_s4u_Comm>` that consumes the *transmitting power* of
:ref:`Link <API_s4u_Link>` resources, or an :ref:`Exec <API_s4u_Exec>`
that consumes the *computing power* of :ref:`Host <API_s4u_Host>` resources.
See also the :ref:`full API <API_s4u_Activity>` below.

=======================
Asynchronous Activities
=======================

Every activity can be either **blocking** or **asynchronous**. For
example, :cpp:func:`s4u::Mailbox::put() <simgrid::s4u::Mailbox::put>`
and :cpp:func:`s4u::Mailbox::get() <simgrid::s4u::Mailbox::get>`
create blocking communications: the actor is blocked until the
completion of that communication. Asynchronous communications do not
block the actor during their execution but progress on their own.

Once your asynchronous activity is started, you can test for its
completion using :cpp:func:`s4u::Activity::test() <simgrid::s4u::Activity::test>`.
This function returns ``true`` if the activity is completed already.
You can also use :cpp:func:`s4u::Activity::wait() <simgrid::s4u::Activity::wait>`
to block until the completion of the activity. To wait for at most a given amount of time,
use  :cpp:func:`s4u::Activity::wait_for() <simgrid::s4u::Activity::wait_for>`.
Finally, to wait at most until a specified time limit, use
:cpp:func:`s4u::Activity::wait_until() <simgrid::s4u::Activity::wait_until>`.

Every kind of activity can be asynchronous.
:ref:`s4u::CommPtr <API_s4u_Comm>` are created with :cpp:func:`s4u::Mailbox::put_async() <simgrid::s4u::Mailbox::put_async>` and
:cpp:func:`s4u::Mailbox::get_async() <simgrid::s4u::Mailbox::get_async>`;
:ref:`s4u::IoPtr <API_s4u_Io>` are created with :cpp:func:`s4u::Disk::read_async() <simgrid::s4u::Disk::read_async>` and
:cpp:func:`s4u::Disk::write_async() <simgrid::s4u::Disk::write_async>`; and
:ref:`s4u::ExecPtr <API_s4u_Exec>` are created with
:cpp:func:`s4u::Host::exec_async() <simgrid::s4u::Host::exec_async>`.
In the future, it will become possible to have asynchronous IPC such as asynchronous mutex lock requests (it is already possible
internally, but the interface is not exposed in S4U yet).

If you want for the completion of any activity in a given set, to react to the earlier occuring completion, then you need an
:ref:`activity set <API_s4u_ActivitySet>`. Please refer to the :ref:`relevant examples <s4u_ex_activityset>` for more information.

=====================
Activities Life Cycle
=====================

Sometimes, you want to change the setting of an activity before it even starts.

.. todo:: write this section

=====================
Repeatable Activities
=====================

In order to simulate the execution of Dataflow applications, we introduced the
concept of |API_s4u_Tasks_link|, that can be seen as repeatable activities. A Dataflow
is defined as a graph of |API_s4u_Tasks_link|, where each |API_s4u_Tasks_link| has a set of
successors and predecessors. When a |API_s4u_Tasks_link| ends it sends a token to each
of its successors. Each |API_s4u_Tasks_link| has to receive a token from each of its
predecessor to start. Tokens can carry any user-defined data.

|API_s4u_Tasks_link| are composed of several instances: a dispatcher, a collector, and
instance_0 to instance_n. The dispatcher rely on a load balancing function to select
the next instance to fire. Once this instance finishes it fires the collector.

Each instance of an :ref:`ExecTask <API_s4u_ExecTask>` can be placed on a different host.
:ref:`Comm <API_s4u_Comm>` activities are automatically created when an instance triggers
another instance on a different host. Each instance has its own parallelism degree
to scale horizontally on several cores.

To initiate the execution of a Dataflow, it is possible to some make
|API_s4u_Tasks_link| fire one or more activities without waiting for any token with the
:cpp:func:`s4u::Task::enqueue_firings() <simgrid::s4u::Task::enqueue_firings>`
function.

The parameters of Tasks can be redefined at runtime by attaching
callbacks to the
:cpp:func:`s4u::Task::on_this_start <simgrid::s4u::Task::on_this_start>`
and
:cpp:func:`s4u::Task::on_this_completion <simgrid::s4u::Task::on_this_completion>`
signals. The former is triggered by instances others than the dispatcher and the collector,
and the latter is triggered by the collector.



.. _s4u_mailbox:

Mailboxes
*********

Please also refer to the :ref:`API reference for s4u::Mailbox
<API_s4u_Mailbox>`.

===================
What are Mailboxes?
===================

|API_s4u_Mailboxes|_ are rendezvous points for network communications,
similar to URLs on which you could post and retrieve data. Actually,
the mailboxes are not involved in the communication once it starts,
but only to find the contact with which you want to communicate.

They are similar to many common things: The phone number, which allows
the caller to find the receiver. The Twitter hashtag, which helps
senders and receivers to find each other. In TCP, the pair
``{host name, host port}`` to which you can connect to find your peer.
In HTTP, URLs through which the clients can connect to the servers.
In ZeroMQ, the queues are used to match senders and receivers.

One big difference with most of these systems is that no actor is the
exclusive owner of a mailbox, neither in sending nor in receiving.
Many actors can send into and/or receive from the same mailbox.  TCP
socket ports for example are shared on the sender side but exclusive
on the receiver side (only one process can receive from a given socket
at a given point of time).

A big difference with TCP sockets or MPI communications is that
communications do not start right away after a
:cpp:func:`Mailbox::put() <simgrid::s4u::Mailbox::put>`, but wait
for the corresponding :cpp:func:`Mailbox::get() <simgrid::s4u::Mailbox::get>`.
You can change this by :ref:`declaring a receiving actor <s4u_receiving_actor>`.

A big difference with Twitter hashtags is that SimGrid does not
offer easy support to broadcast a given message to many
receivers. So that would be like a Twitter tag where each message
is consumed by the first receiver.

A big difference with the ZeroMQ queues is that you cannot filter
on the data you want to get from the mailbox. To model such settings
in SimGrid, you'd have one mailbox per potential topic, and subscribe
to each topic individually with a
:cpp:func:`get_async() <simgrid::s4u::Mailbox::get_async>` on each mailbox.
Then, use an :ref:`class ActivtySet <API_s4u_ActivitySet>` to get the first
message on any of the mailboxes you are subscribed to.

The mailboxes are not located on the network, and you can access
them without any latency. The network delays are only related to the
location of the sender and receiver once the match between them is
done on the mailbox. This is just like the phone number that you
can use locally, and the geographical distance only comes into play
once you start the communication by dialing this number.

=====================
How to use Mailboxes?
=====================

You can retrieve any existing mailbox from its name (which is a
unique string, just like a Twitter tag). This results in a
versatile tool that can be used to build many different
situations.

To model classical socket communications, use "hostname:port" as
mailbox names, and make sure that only one actor reads into a given
mailbox. This does not make it easy to build a perfectly realistic
model of the TCP sockets, but in most cases, this system is too
cumbersome for your simulations anyway. You probably want something
simpler, that turns out to be easy to build with the mailboxes.

Many SimGrid examples use a sort of yellow page system where the
mailbox names are the name of the service (such as "worker",
"master", or "reducer"). That way, you don't have to know where your
peer is located to contact it. You don't even need its name. Its
function is enough for that. This also gives you some sort of load
balancing for free if more than one actor pulls from the mailbox:
the first actor that can deal with the request will handle it.

=========================================
How are put() and get() requests matched?
=========================================

The matching algorithm simple: first come, first serve. When a new
send arrives, it matches the oldest enqueued receive. If no receive is
currently enqueued, then the incoming send is enqueued. As you can
see, the mailbox cannot contain both send and receive requests: all
enqueued requests must be of the same sort.

.. _s4u_receiving_actor:

===========================
Declaring a Receiving Actor
===========================

The last twist is that by default in the simulator, the data starts
to be exchanged only when both the sender and the receiver are
announced (it waits until both :cpp:func:`put() <simgrid::s4u::Mailbox::put()>`
and :cpp:func:`get() <simgrid::s4u::Mailbox::get()>` are posted).
In TCP, since you establish connections beforehand, the data starts to
flow as soon as the sender posts it, even if the receiver did not post
its :cpp:func:`put() <simgrid::s4u::Mailbox::put()>` yet.

To model this in SimGrid, you can declare a specific receiver to a
given mailbox (with the function
:cpp:func:`set_receiver() <simgrid::s4u::Mailbox::set_receiver()>`).
That way, any :cpp:func:`put() <simgrid::s4u::Mailbox::put()>`
posted to that mailbox will start as soon as possible, and the data
will already be there on the receiver host when the receiver actor
posts its :cpp:func:`get() <simgrid::s4u::Mailbox::get()>`

Note that being permanent receivers of a mailbox prevents actors to be
garbage-collected. If your simulation creates many short-lived actors
that are marked as permanent receiver, you should call
``mailbox->set_receiver(nullptr)`` by the end of the actors so that their
memory gets properly reclaimed. This call should be at the end of the
actor's function, not in an on_exit callback.

===============================
Communicating without Mailboxes
===============================

Sometimes you don't want to simulate communications between actors as
allowed by mailboxes, but you want to create a direct communication
between two arbitrary hosts. This can arise when you write a
high-level model of a centralized scheduler, or when you model direct
communications such as one-sided communications in MPI or remote
memory direct access in PGAS.

For that, :cpp:func:`Comm::sendto() <simgrid::s4u::Comm::sendto()>`
simulates a direct communication between the two specified hosts. No
mailbox is used, and there is no rendezvous between actors. You can
freely mix such direct communications and rendezvous-based
communications. Alternatively, :cpp:func:`Comm::sendto_init()
<simgrid::s4u::Comm::sendto_init()>` and
:cpp:func:`Comm::sendto_async() <simgrid::s4u::Comm::sendto_async()>`
create asynchronous direct communications.

.. _s4u_raii:

Memory Management
*****************

For sake of simplicity, we use `RAII
<https://en.wikipedia.org/wiki/Resource_Acquisition_Is_Initialization>`_
for many classes in S4U. This is an idiom where resources are automatically
managed through the context. Provided that you never manipulate
objects of type Foo directly but always FooPtr references (which are
defined as `boost::intrusive_ptr
<http://www.boost.org/doc/libs/1_61_0/libs/smart_ptr/intrusive_ptr.html>`_
<Foo>), you will never have to explicitly release the resource that
you use nor to free the memory of unused objects.
Here is a little example:

.. code-block:: cpp

   void myFunc()
   {
     simgrid::s4u::MutexPtr mutex = simgrid::s4u::Mutex::create(); // Too bad we cannot use `new`

     mutex->lock();   // use the mutex as a simple reference
     //  bla bla
     mutex->unlock();

   } // The mutex gets automatically freed because the only existing reference gets out of scope

Note that Mailboxes, Hosts, and Links are not handled through smart
pointers (yet?). This means that it is currently impossible to destroy a
mailbox or a link. You can still destroy a host (but probably
shouldn't), using :cpp:func:`simgrid::s4u::Host::destroy`.

API Reference
*************

.. _API_s4u_simulation_object:

==================
Simulation objects
==================

.. _API_s4u_Actor:

==============
⁣  class Actor
==============

.. tabs::

   .. group-tab:: C++

      .. doxygenclass:: simgrid::s4u::Actor

      .. doxygentypedef:: aid_t

   .. group-tab:: Java

      .. javaclass:: org.simgrid.s4u.Actor

   .. group-tab:: Python

      .. autoclass:: simgrid.Actor

Basic management
----------------

.. tabs::

   .. group-tab:: C++

      .. code:: C++

         #include <simgrid/s4u/Actor.hpp>

      .. doxygentypedef:: ActorPtr

   .. group-tab:: Python

      .. code:: Python

         from simgrid import Actor

   .. group-tab:: C

      .. code:: C

         #include <simgrid/actor.h>

      .. doxygentypedef:: sg_actor_t
      .. doxygentypedef:: const_sg_actor_t
      .. doxygenfunction:: sg_actor_ref
      .. doxygenfunction:: sg_actor_unref


Creating actors
---------------

See also :ref:`the relevant example <s4u_ex_actors_create>`.

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Actor::create(const std::string &name, s4u::Host *host, const std::function< void()> &code)
      .. doxygenfunction:: simgrid::s4u::Actor::create(const std::string &name, s4u::Host *host, F code)
      .. doxygenfunction:: simgrid::s4u::Actor::create(const std::string &name, s4u::Host *host, F code, Args... args)
      .. doxygenfunction:: simgrid::s4u::Actor::create(const std::string &name, s4u::Host *host, const std::string &function, std::vector< std::string > args)

      .. doxygenfunction:: simgrid::s4u::Actor::init(const std::string &name, s4u::Host *host)
      .. doxygenfunction:: simgrid::s4u::Actor::start(const std::function< void()> &code)
      .. doxygenfunction:: simgrid::s4u::Actor::set_stacksize

   .. group-tab:: Python

      .. automethod:: simgrid.Actor.create

   .. group-tab:: C

      .. doxygentypedef:: xbt_main_func_t

      .. doxygenfunction:: sg_actor_create(const char *name, sg_host_t host, xbt_main_func_t code, int argc, char *const *argv)
      .. doxygenfunction:: sg_actor_init(const char *name, sg_host_t host)
      .. doxygenfunction:: sg_actor_start(sg_actor_t actor, xbt_main_func_t code, int argc, char *const *argv)
      .. doxygenfunction:: sg_actor_start_voidp
      .. doxygenfunction:: sg_actor_set_stacksize

      .. doxygenfunction:: sg_actor_attach_pthread(const char *name, void *data, sg_host_t host)
      .. doxygenfunction:: sg_actor_detach()

   .. group-tab:: Java

      In Java, actors are created by subclassing ``Actor`` and implementing its ``run()`` method,
      which plays the role of the ``code`` functions or lambdas used in the other languages.

      .. javamethod:: org.simgrid.s4u.Actor.run

      See also :ref:`s4u_ex_actor_attach` for an example of use of ``sg_actor_attach_pthread()`` and ``sg_actor_detach()``.

Retrieving actors
-----------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Actor::by_pid(aid_t pid)
      .. doxygenfunction:: simgrid::s4u::Actor::self()

   .. group-tab:: Python

      .. automethod:: simgrid.Actor.by_pid
      .. automethod:: simgrid.Actor.self

   .. group-tab:: C

      .. doxygenfunction:: sg_actor_by_pid(aid_t pid)
      .. doxygenfunction:: sg_actor_self()
      .. doxygenfunction:: sg_actor_list()

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Actor.by_pid
      .. javamethod:: org.simgrid.s4u.Actor.self

Querying info
-------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Actor::get_cname
      .. doxygenfunction:: simgrid::s4u::Actor::get_name
      .. doxygenfunction:: simgrid::s4u::Actor::get_pid
      .. doxygenfunction:: simgrid::s4u::Actor::get_ppid
      .. doxygenfunction:: simgrid::s4u::Actor::get_properties() const
      .. doxygenfunction:: simgrid::s4u::Actor::get_property(const std::string &key) const
      .. doxygenfunction:: simgrid::s4u::Actor::set_property(const std::string &key, const std::string &value)

      .. doxygenfunction:: simgrid::s4u::Actor::get_host
      .. doxygenfunction:: simgrid::s4u::Actor::set_host

      .. doxygenfunction:: simgrid::s4u::Actor::get_refcount
      .. doxygenfunction:: simgrid::s4u::Actor::get_impl

   .. group-tab:: Python

      .. autoattribute:: simgrid.Actor.name
      .. autoattribute:: simgrid.Actor.host
      .. autoattribute:: simgrid.Actor.pid
      .. autoattribute:: simgrid.Actor.ppid

   .. group-tab:: C

      .. doxygenfunction:: sg_actor_get_name(const_sg_actor_t actor)
      .. doxygenfunction:: sg_actor_get_pid(const_sg_actor_t actor)
      .. doxygenfunction:: sg_actor_get_ppid(const_sg_actor_t actor)
      .. doxygenfunction:: sg_actor_get_property_names(const_sg_actor_t actor, int* size)
      .. doxygenfunction:: sg_actor_get_property_value(const_sg_actor_t actor, const char *name)

      .. doxygenfunction:: sg_actor_get_host(const_sg_actor_t actor)
      .. doxygenfunction:: sg_actor_set_host(sg_actor_t actor, sg_host_t host)

      .. doxygenfunction:: sg_actor_get_data(const_sg_actor_t actor)
      .. doxygenfunction:: sg_actor_set_data(sg_actor_t actor, void *userdata)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Actor.get_name
      .. javamethod:: org.simgrid.s4u.Actor.get_pid
      .. javamethod:: org.simgrid.s4u.Actor.get_ppid
      .. javamethod:: org.simgrid.s4u.Actor.get_property
      .. javamethod:: org.simgrid.s4u.Actor.set_property
      .. javamethod:: org.simgrid.s4u.Actor.get_host
      .. javamethod:: org.simgrid.s4u.Actor.set_host

Suspending and resuming actors
------------------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Actor::suspend()
      .. doxygenfunction:: simgrid::s4u::Actor::resume()
      .. doxygenfunction:: simgrid::s4u::Actor::is_suspended

   .. group-tab:: Python

      .. automethod:: simgrid.Actor.resume
      .. automethod:: simgrid.Actor.suspend
      .. automethod:: simgrid.Actor.is_suspended

   .. group-tab:: C

      .. doxygenfunction:: sg_actor_suspend(sg_actor_t actor)
      .. doxygenfunction:: sg_actor_resume(sg_actor_t actor)
      .. doxygenfunction:: sg_actor_is_suspended(const_sg_actor_t actor)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Actor.suspend
      .. javamethod:: org.simgrid.s4u.Actor.resume
      .. javamethod:: org.simgrid.s4u.Actor.is_suspended

Specifying when actors should terminate
---------------------------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Actor::kill()
      .. doxygenfunction:: simgrid::s4u::Actor::kill_all()
      .. doxygenfunction:: simgrid::s4u::Actor::set_kill_time(double time)
      .. doxygenfunction:: simgrid::s4u::Actor::get_kill_time

      .. doxygenfunction:: simgrid::s4u::Actor::restart()
      .. doxygenfunction:: simgrid::s4u::Actor::daemonize()
      .. doxygenfunction:: simgrid::s4u::Actor::is_daemon

   .. group-tab:: Python

      .. automethod:: simgrid.Actor.kill
      .. automethod:: simgrid.Actor.kill_all

      .. automethod:: simgrid.Actor.daemonize
      .. automethod:: simgrid.Actor.is_daemon

   .. group-tab:: C

      .. doxygenfunction:: sg_actor_kill(sg_actor_t actor)
      .. doxygenfunction:: sg_actor_kill_all()
      .. doxygenfunction:: sg_actor_set_kill_time(sg_actor_t actor, double kill_time)

      .. doxygenfunction:: sg_actor_restart(sg_actor_t actor)
      .. doxygenfunction:: sg_actor_daemonize(sg_actor_t actor)
      .. doxygenfunction:: sg_actor_is_daemon

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Actor.kill
      .. javamethod:: org.simgrid.s4u.Actor.kill_all
      .. javamethod:: org.simgrid.s4u.Actor.set_kill_time
      .. javamethod:: org.simgrid.s4u.Actor.get_kill_time
      .. javamethod:: org.simgrid.s4u.Actor.daemonize
      .. javamethod:: org.simgrid.s4u.Actor.is_daemon
      .. javamethod:: org.simgrid.s4u.Actor.restart

.. _API_s4u_Actor_end:

Reacting to the end of actors
-----------------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Actor::on_exit
      .. doxygenfunction:: simgrid::s4u::Actor::join() const
      .. doxygenfunction:: simgrid::s4u::Actor::join(double timeout) const
      .. doxygenfunction:: simgrid::s4u::Actor::set_auto_restart(bool autorestart)
      .. doxygenfunction:: simgrid::s4u::Actor::get_restart_count

   .. group-tab:: Python

      .. automethod:: simgrid.Actor.join

   .. group-tab:: C

      .. doxygenfunction:: sg_actor_on_exit
      .. doxygenfunction:: sg_actor_join(const_sg_actor_t actor, double timeout)
      .. doxygenfunction:: sg_actor_set_auto_restart(sg_actor_t actor, int auto_restart)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Actor.on_exit
      .. javamethod:: org.simgrid.s4u.Actor.join
      .. javamethod:: org.simgrid.s4u.Actor.set_auto_restart
      .. javamethod:: org.simgrid.s4u.Actor.get_restart_count

Signals
-------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Actor::on_creation_cb
      .. doxygenfunction:: simgrid::s4u::Actor::on_host_change_cb
      .. doxygenfunction:: simgrid::s4u::Actor::on_sleep_cb
      .. doxygenfunction:: simgrid::s4u::Actor::on_suspend_cb
      .. doxygenfunction:: simgrid::s4u::Actor::on_resume_cb
      .. doxygenfunction:: simgrid::s4u::Actor::on_wake_up_cb
      .. doxygenfunction:: simgrid::s4u::Actor::on_termination_cb
      .. doxygenfunction:: simgrid::s4u::Actor::on_destruction_cb
      .. doxygenfunction:: simgrid::s4u::Actor::on_this_host_change_cb
      .. doxygenfunction:: simgrid::s4u::Actor::on_this_sleep_cb
      .. doxygenfunction:: simgrid::s4u::Actor::on_this_suspend_cb
      .. doxygenfunction:: simgrid::s4u::Actor::on_this_resume_cb
      .. doxygenfunction:: simgrid::s4u::Actor::on_this_wake_up_cb
      .. doxygenfunction:: simgrid::s4u::Actor::on_this_termination_cb
      .. doxygenfunction:: simgrid::s4u::Actor::on_this_destruction_cb

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Actor.on_creation_cb
      .. javamethod:: org.simgrid.s4u.Actor.on_this_host_change_cb
      .. javamethod:: org.simgrid.s4u.Actor.on_this_sleep_cb
      .. javamethod:: org.simgrid.s4u.Actor.on_this_suspend_cb
      .. javamethod:: org.simgrid.s4u.Actor.on_this_resume_cb
      .. javamethod:: org.simgrid.s4u.Actor.on_this_wake_up_cb
      .. javamethod:: org.simgrid.s4u.Actor.on_termination_cb
      .. javaclass:: CallbackActor

.. _API_s4u_this_actor:

====================
⁣  The current actor
====================

These functions can be used in your user code to interact with the actor
currently running (the one retrieved with :cpp:func:`simgrid::s4u::Actor::self`).
Using these functions can greatly improve the code readability.

Querying info
-------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::this_actor::get_cname()
      .. doxygenfunction:: simgrid::s4u::this_actor::get_name()
      .. doxygenfunction:: simgrid::s4u::this_actor::get_pid()
      .. doxygenfunction:: simgrid::s4u::this_actor::get_ppid()
      .. doxygenfunction:: simgrid::s4u::this_actor::is_maestro()

      .. doxygenfunction:: simgrid::s4u::this_actor::get_host()
      .. doxygenfunction:: simgrid::s4u::this_actor::set_host
      .. doxygenfunction:: simgrid::s4u::this_actor::get_engine()

   .. group-tab:: Python

      .. autofunction:: simgrid.this_actor.get_host
      .. autofunction:: simgrid.this_actor.set_host
      .. autofunction:: simgrid.this_actor.get_name

      .. autofunction:: simgrid.this_actor.get_pid
      .. autofunction:: simgrid.this_actor.get_ppid

   .. group-tab:: C

      .. doxygenfunction:: sg_actor_self_get_data()
      .. doxygenfunction:: sg_actor_self_set_data(void *data)
      .. doxygenfunction:: sg_actor_self_get_name()
      .. doxygenfunction:: sg_actor_self_get_pid()
      .. doxygenfunction:: sg_actor_self_get_ppid()
      .. doxygenfunction:: sg_host_self()
      .. doxygenfunction:: sg_host_self_get_name()

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Actor.get_engine

Suspending and resuming
-----------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::this_actor::suspend()
      .. doxygenfunction:: simgrid::s4u::this_actor::yield()

   .. group-tab:: Python

      .. autofunction:: simgrid.this_actor.suspend
      .. autofunction:: simgrid.this_actor.yield_

   .. group-tab:: C

      .. doxygenfunction:: sg_actor_yield()

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Actor.suspend
      .. javamethod:: org.simgrid.s4u.Actor.yield

Logging messages
----------------

.. tabs::

   .. group-tab:: C++

      Please refer to :ref:`the relevant documentation <logging_prog>`.

   .. group-tab:: Python

       .. autofunction:: simgrid.this_actor.debug
       .. autofunction:: simgrid.this_actor.verbose
       .. autofunction:: simgrid.this_actor.info
       .. autofunction:: simgrid.this_actor.warning
       .. autofunction:: simgrid.this_actor.error

   .. group-tab:: C

      Please refer to :ref:`the relevant documentation <logging_prog>`.

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Engine.debug
      .. javamethod:: org.simgrid.s4u.Engine.verbose
      .. javamethod:: org.simgrid.s4u.Engine.info
      .. javamethod:: org.simgrid.s4u.Engine.warn
      .. javamethod:: org.simgrid.s4u.Engine.error
      .. javamethod:: org.simgrid.s4u.Engine.critical

Sleeping
--------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::this_actor::sleep_for(double duration)
      .. doxygenfunction:: simgrid::s4u::this_actor::sleep_for(std::chrono::duration< Rep, Period > duration)
      .. doxygenfunction:: simgrid::s4u::this_actor::sleep_until(const SimulationTimePoint< Duration > &wakeup_time)
      .. doxygenfunction:: simgrid::s4u::this_actor::sleep_until(double wakeup_time)

   .. group-tab:: Python

      .. autofunction:: simgrid.this_actor.sleep_for
      .. autofunction:: simgrid.this_actor.sleep_until

   .. group-tab:: C

      .. doxygenfunction:: sg_actor_sleep_for(double duration)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Actor.sleep_until

Simulating executions
---------------------

Simulate the execution of some code on this actor. You can either simulate
parallel or sequential code and you can either block upon the termination of
the execution, or start an asynchronous activity.

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::this_actor::exec_async
      .. doxygenfunction:: simgrid::s4u::this_actor::exec_init(const std::vector< s4u::Host * > &hosts, const std::vector< double > &flops_amounts, const std::vector< double > &bytes_amounts)
      .. doxygenfunction:: simgrid::s4u::this_actor::exec_init(double flops_amounts)
      .. doxygenfunction:: simgrid::s4u::this_actor::execute(double flop)
      .. doxygenfunction:: simgrid::s4u::this_actor::execute(double flop, double priority)
      .. doxygenfunction:: simgrid::s4u::this_actor::parallel_execute(const std::vector< s4u::Host * > &hosts, const std::vector< double > &flops_amounts, const std::vector< double > &bytes_amounts)
      .. doxygenfunction:: simgrid::s4u::this_actor::thread_execute(double flop_amounts, int thread_count)
      .. doxygenfunction:: simgrid::s4u::this_actor::thread_execute(s4u::Host *host, double flop_amounts, int thread_count)
      .. doxygenfunction:: simgrid::s4u::this_actor::thread_execute_async(double flop_amounts, int thread_count)
      .. doxygenfunction:: simgrid::s4u::this_actor::thread_execute_async(s4u::Host *host, double flop_amounts, int thread_count)

   .. group-tab:: Python

      .. autofunction:: simgrid.this_actor.exec_async
      .. autofunction:: simgrid.this_actor.exec_init
      .. autofunction:: simgrid.this_actor.execute
      .. autofunction:: simgrid.this_actor.parallel_execute
      .. autofunction:: simgrid.this_actor.thread_execute
      .. autofunction:: simgrid.this_actor.thread_execute_async

   .. group-tab:: C

      .. doxygenfunction:: sg_actor_execute(double flops)
      .. doxygenfunction:: sg_actor_execute_with_priority(double flops, double priority)
      .. doxygenfunction:: sg_actor_exec_init(double computation_amount)
      .. doxygenfunction:: sg_actor_exec_async(double computation_amount)
      .. doxygenfunction:: sg_actor_parallel_exec_init(int host_nb, const sg_host_t* host_list, double* flops_amount, double* bytes_amount);

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Actor.exec_async
      .. javamethod:: org.simgrid.s4u.Actor.exec_init
      .. javamethod:: org.simgrid.s4u.Actor.execute
      .. javamethod:: org.simgrid.s4u.Actor.parallel_execute
      .. javamethod:: org.simgrid.s4u.Actor.thread_execute

Exiting
-------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::this_actor::exit()
      .. doxygenfunction:: simgrid::s4u::this_actor::on_exit(const std::function< void(bool)> &fun)

   .. group-tab:: Python

      .. autofunction:: simgrid.this_actor.exit
      .. autofunction:: simgrid.this_actor.on_exit

   .. group-tab:: c

      See also :cpp:func:`sg_actor_on_exit`.

      .. doxygenfunction:: sg_actor_exit

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Actor.exit

.. _API_s4u_Engine:

====================
⁣  Simulation Engine
====================

.. tabs::

   .. group-tab:: C++

      .. doxygenclass:: simgrid::s4u::Engine

   .. group-tab:: Java

      .. javaclass:: org.simgrid.s4u.Engine

   .. group-tab:: Python

      .. autoclass:: simgrid.Engine

Engin initialization
--------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Engine::Engine(int *argc, char **argv)
      .. doxygenfunction:: simgrid::s4u::Engine::is_initialized()
      .. doxygenfunction:: simgrid::s4u::Engine::get_instance()

   .. group-tab:: Python

       .. automethod:: simgrid.Engine.__init__
       .. autoattribute:: simgrid.Engine.instance

   .. group-tab:: C

      .. doxygenfunction:: simgrid_init

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Engine.Engine
      .. javamethod:: org.simgrid.s4u.Engine.get_instance

Simulation setup
----------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Engine::set_config(const std::string &str)
      .. doxygenfunction:: simgrid::s4u::Engine::set_config(const std::string &name, bool value)
      .. doxygenfunction:: simgrid::s4u::Engine::set_config(const std::string &name, double value)
      .. doxygenfunction:: simgrid::s4u::Engine::set_config(const std::string &name, int value)
      .. doxygenfunction:: simgrid::s4u::Engine::set_config(const std::string &name, const std::string &value)

      .. doxygenfunction:: simgrid::s4u::Engine::load_deployment
      .. doxygenfunction:: simgrid::s4u::Engine::load_platform
      .. doxygenfunction:: simgrid::s4u::Engine::flatify_platform
      .. doxygenfunction:: simgrid::s4u::Engine::register_actor(const std::string &name)
      .. doxygenfunction:: simgrid::s4u::Engine::register_actor(const std::string &name, F code)
      .. doxygenfunction:: simgrid::s4u::Engine::register_default(const std::function< void(int, char **)> &code)
      .. doxygenfunction:: simgrid::s4u::Engine::register_default(const kernel::actor::ActorCodeFactory &factory)

      .. doxygenfunction:: simgrid::s4u::Engine::register_function(const std::string &name, const std::function< void(int, char **)> &code)
      .. doxygenfunction:: simgrid::s4u::Engine::register_function(const std::string &name, const std::function< void(std::vector< std::string >)> &code)
      .. doxygenfunction:: simgrid::s4u::Engine::register_function(const std::string &name, const kernel::actor::ActorCodeFactory &factory)

      .. doxygenfunction:: simgrid::s4u::Engine::seal_platform() const
      .. doxygenfunction:: simgrid::s4u::Engine::get_hosts_from_MPI_hostfile(const std::string& hostfile) const

   .. group-tab:: Python

       .. automethod:: simgrid.Engine.load_deployment
       .. automethod:: simgrid.Engine.load_platform
       .. automethod:: simgrid.Engine.register_actor

   .. group-tab:: C

      .. doxygenfunction:: simgrid_load_deployment
      .. doxygenfunction:: simgrid_load_platform
      .. doxygenfunction:: simgrid_register_default
      .. doxygenfunction:: simgrid_register_function

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Engine.set_config
      .. javamethod:: org.simgrid.s4u.Engine.load_deployment
      .. javamethod:: org.simgrid.s4u.Engine.load_platform
      .. javamethod:: org.simgrid.s4u.Engine.seal_platform
      .. javamethod:: org.simgrid.s4u.Engine.flatify_platform
      .. javamethod:: org.simgrid.s4u.Engine.get_hosts_from_MPI_hostfile


Run the simulation
------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Engine::get_clock()
      .. doxygenfunction:: simgrid::s4u::Engine::run
      .. doxygenfunction:: simgrid::s4u::Engine::run_until

   .. group-tab:: Python

      .. autoattribute:: simgrid.Engine.clock
      .. automethod:: simgrid.Engine.run
      .. automethod:: simgrid.Engine.run_until

   .. group-tab:: C

      .. doxygenfunction:: simgrid_get_clock
      .. doxygenfunction:: simgrid_run
      .. doxygenfunction:: simgrid_run_until

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Engine.get_clock
      .. javamethod:: org.simgrid.s4u.Engine.run
      .. javamethod:: org.simgrid.s4u.Engine.run_until

Retrieving actors
-----------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Engine::get_actor_count
      .. doxygenfunction:: simgrid::s4u::Engine::get_all_actors
      .. doxygenfunction:: simgrid::s4u::Engine::get_filtered_actors
      .. doxygenfunction:: simgrid::s4u::Engine::get_actor_max_pid() const

   .. group-tab:: Python

      .. autoattribute:: simgrid.Engine.all_actors

   .. group-tab:: C

      .. doxygenfunction:: sg_actor_count()

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Engine.get_actor_count
      .. javamethod:: org.simgrid.s4u.Engine.get_all_actors
      .. javamethod:: org.simgrid.s4u.Engine.get_actor_max_pid

Retrieving hosts
----------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Engine::get_all_hosts
      .. doxygenfunction:: simgrid::s4u::Engine::get_host_count
      .. doxygenfunction:: simgrid::s4u::Engine::get_filtered_hosts
      .. doxygenfunction:: simgrid::s4u::Engine::host_by_name
      .. doxygenfunction:: simgrid::s4u::Engine::host_by_name_or_null

   .. group-tab:: Python

      .. autoattribute:: simgrid.Engine.all_hosts
      .. automethod:: simgrid.Engine.host_by_name

   .. group-tab:: C

      See also :cpp:func:`sg_host_list` and :cpp:func:`sg_host_count`.

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Engine.get_all_hosts
      .. javamethod:: org.simgrid.s4u.Engine.get_host_count
      .. javamethod:: org.simgrid.s4u.Engine.host_by_name

Retrieving links
----------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Engine::get_all_links
      .. doxygenfunction:: simgrid::s4u::Engine::get_link_count
      .. doxygenfunction:: simgrid::s4u::Engine::get_filtered_links
      .. doxygenfunction:: simgrid::s4u::Engine::link_by_name
      .. doxygenfunction:: simgrid::s4u::Engine::link_by_name_or_null

   .. group-tab:: Python

      .. autoattribute:: simgrid.Engine.all_links
      .. automethod:: simgrid.Engine.link_by_name

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Engine.get_all_links
      .. javamethod:: org.simgrid.s4u.Engine.get_link_count
      .. javamethod:: org.simgrid.s4u.Engine.link_by_name

Interacting with the routing
----------------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Engine::get_all_netpoints
      .. doxygenfunction:: simgrid::s4u::Engine::get_all_netzones
      .. doxygenfunction:: simgrid::s4u::Engine::get_filtered_netzones
      .. doxygenfunction:: simgrid::s4u::Engine::get_netzone_root
      .. doxygenfunction:: simgrid::s4u::Engine::netpoint_by_name_or_null
      .. doxygenfunction:: simgrid::s4u::Engine::netzone_by_name_or_null

   .. group-tab:: Python

      .. autoattribute:: simgrid.Engine.all_netpoints
      .. autoattribute:: simgrid.Engine.netzone_root
      .. automethod:: simgrid.Engine.netpoint_by_name
      .. automethod:: simgrid.Engine.netzone_by_name

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Engine.get_netzone_root
      .. javamethod:: org.simgrid.s4u.Engine.get_all_netzones
      .. javamethod:: org.simgrid.s4u.Engine.netzone_by_name

Signals
-------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Engine::on_platform_created_cb
      .. doxygenfunction:: simgrid::s4u::Engine::on_platform_creation_cb
      .. doxygenfunction:: simgrid::s4u::Engine::on_simulation_start_cb
      .. doxygenfunction:: simgrid::s4u::Engine::on_simulation_end_cb
      .. doxygenfunction:: simgrid::s4u::Engine::on_time_advance_cb
      .. doxygenfunction:: simgrid::s4u::Engine::on_deadlock_cb

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Engine.on_platform_created_cb
      .. javamethod:: org.simgrid.s4u.Engine.on_platform_creation_cb
      .. javamethod:: org.simgrid.s4u.Engine.on_simulation_start_cb
      .. javamethod:: org.simgrid.s4u.Engine.on_simulation_end_cb
      .. javamethod:: org.simgrid.s4u.Engine.on_time_advance_cb
      .. javamethod:: org.simgrid.s4u.Engine.on_deadlock_cb

Retrieving mailboxes and message queues
----------------------------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Engine::mailbox_by_name_or_create(const std::string& name) const
      .. doxygenfunction:: simgrid::s4u::Engine::message_queue_by_name_or_create(const std::string& name) const

   .. group-tab:: Python

      .. automethod:: simgrid.Engine.mailbox_by_name_or_create
      .. automethod:: simgrid.Engine.message_queue_by_name_or_create

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Engine.mailbox_by_name
      .. javamethod:: org.simgrid.s4u.Engine.message_queue_by_name

Loading DAGs
------------

These free functions load a DAG of activities from a file, in various formats.

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::create_DAG_from_dot(const std::string& filename)
      .. doxygenfunction:: simgrid::s4u::create_DAG_from_DAX(const std::string& filename)
      .. doxygenfunction:: simgrid::s4u::create_DAG_from_json(const std::string& filename)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Engine.create_DAG_from_dot
      .. javamethod:: org.simgrid.s4u.Engine.create_DAG_from_DAX
      .. javamethod:: org.simgrid.s4u.Engine.create_DAG_from_json

Plugins
-------

These functions activate the optional plugins, that must be initialized before the platform gets loaded.
They are only provided as plain C functions but are the way to go in C++ too.

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: sg_link_energy_plugin_init()
      .. doxygenfunction:: sg_wifi_energy_plugin_init()
      .. doxygenfunction:: sg_host_load_plugin_init()
      .. doxygenfunction:: sg_link_load_plugin_init()
      .. doxygenfunction:: sg_vm_live_migration_plugin_init()

   .. group-tab:: C

      .. doxygenfunction:: sg_link_energy_plugin_init()
         :noindex:
      .. doxygenfunction:: sg_wifi_energy_plugin_init()
         :noindex:
      .. doxygenfunction:: sg_host_load_plugin_init()
         :noindex:
      .. doxygenfunction:: sg_link_load_plugin_init()
         :noindex:
      .. doxygenfunction:: sg_vm_live_migration_plugin_init()
         :noindex:

   .. group-tab:: Python

      .. autofunction:: simgrid.sg_link_energy_plugin_init
      .. autofunction:: simgrid.sg_wifi_energy_plugin_init
      .. autofunction:: simgrid.sg_host_load_plugin_init
      .. autofunction:: simgrid.sg_vm_live_migration_plugin_init
      .. autofunction:: simgrid.sg_host_carbon_footprint_plugin_init
      .. autofunction:: simgrid.sg_storage_file_system_init

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Engine.plugin_host_load_init
      .. javamethod:: org.simgrid.s4u.Engine.plugin_link_load_init
      .. javamethod:: org.simgrid.s4u.Engine.plugin_vm_live_migration_init

.. _API_s4u_Mailbox:

================
⁣  class Mailbox
================

.. tabs::

   .. group-tab:: C++

      .. doxygenclass:: simgrid::s4u::Mailbox

   .. group-tab:: Java

      .. javaclass:: org.simgrid.s4u.Mailbox

   .. group-tab:: Python

      .. autoclass:: simgrid.Mailbox

Please also refer to the :ref:`full doc on s4u::Mailbox <s4u_mailbox>`.

Basic management
----------------

.. tabs::

   .. group-tab:: C++

      .. code-block:: C++

         #include <simgrid/s4u/Mailbox.hpp>

      Note that there is no MailboxPtr type and that you cannot use the RAII
      idiom on mailboxes because they are internal objects to the simulation
      engine. Once created, there is no way to destroy a mailbox before the end
      of the simulation.

      .. doxygenfunction:: simgrid::s4u::Mailbox::by_name(const std::string &name)

   .. group-tab:: Java

      .. code-block:: Java

         import org.simgrid.s4u.Mailbox;

      .. automethod:: Engine.mailbox_by_name

   .. group-tab:: Python

      .. code-block:: Python

         from simgrid import Engine, Mailbox

      .. automethod:: simgrid.Mailbox.by_name

   .. group-tab:: C

      .. code-block:: C

         #include <simgrid/s4u/mailbox.h>

      .. doxygentypedef:: sg_mailbox_t
      .. doxygentypedef:: const_sg_mailbox_t

      .. doxygenfunction:: sg_mailbox_by_name(const char *alias)

Querying info
-------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Mailbox::get_cname
      .. doxygenfunction:: simgrid::s4u::Mailbox::get_name
      .. doxygenfunction:: simgrid::s4u::Mailbox::size() const
      .. doxygenfunction:: simgrid::s4u::Mailbox::clear()

   .. group-tab:: Python

      .. autoattribute:: simgrid.Mailbox.name

   .. group-tab:: C

      .. doxygenfunction:: sg_mailbox_get_name(const_sg_mailbox_t mailbox)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Mailbox.get_name
      .. javamethod:: org.simgrid.s4u.Mailbox.size
      .. javamethod:: org.simgrid.s4u.Mailbox.clear

Sending data
------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Mailbox::put(void *payload, uint64_t simulated_size_in_bytes)
      .. doxygenfunction:: simgrid::s4u::Mailbox::put(void *payload, uint64_t simulated_size_in_bytes, double timeout)
      .. doxygenfunction:: simgrid::s4u::Mailbox::put_async(void *data, uint64_t simulated_size_in_bytes)
      .. doxygenfunction:: simgrid::s4u::Mailbox::put_init()
      .. doxygenfunction:: simgrid::s4u::Mailbox::put_init(void *data, uint64_t simulated_size_in_bytes)

   .. group-tab:: Python

      .. automethod:: simgrid.Mailbox.put
      .. automethod:: simgrid.Mailbox.put_async
      .. automethod:: simgrid.Mailbox.put_init

   .. group-tab:: C

      .. doxygenfunction:: sg_mailbox_put(sg_mailbox_t mailbox, void *payload, long simulated_size_in_bytes)
      .. doxygenfunction:: sg_mailbox_put_init(sg_mailbox_t mailbox, void *payload, long simulated_size_in_bytes)
      .. doxygenfunction:: sg_mailbox_put_async(sg_mailbox_t mailbox, void *payload, long simulated_size_in_bytes)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Mailbox.put
      .. javamethod:: org.simgrid.s4u.Mailbox.put_async
      .. javamethod:: org.simgrid.s4u.Mailbox.put_init


Receiving data
--------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Mailbox::empty
      .. doxygenfunction:: simgrid::s4u::Mailbox::front
      .. doxygenfunction:: simgrid::s4u::Mailbox::get()
      .. doxygenfunction:: simgrid::s4u::Mailbox::get(double timeout)
      .. doxygenfunction:: simgrid::s4u::Mailbox::get_async(T **data)
      .. doxygenfunction:: simgrid::s4u::Mailbox::get_init()
      .. doxygenfunction:: simgrid::s4u::Mailbox::iprobe
      .. doxygenfunction:: simgrid::s4u::Mailbox::listen
      .. doxygenfunction:: simgrid::s4u::Mailbox::probe
      .. doxygenfunction:: simgrid::s4u::Mailbox::ready

   .. group-tab:: Python

      .. automethod:: simgrid.Mailbox.get
      .. automethod:: simgrid.Mailbox.get_async
      .. automethod:: simgrid.Mailbox.get_init
      .. autoattribute:: simgrid.Mailbox.ready

   .. group-tab:: C

      .. doxygenfunction:: sg_mailbox_get(sg_mailbox_t mailbox)
      .. doxygenfunction:: sg_mailbox_get_async(sg_mailbox_t mailbox, void **data)
      .. doxygenfunction:: sg_mailbox_listen(const char *alias)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Mailbox.empty
      .. javamethod:: org.simgrid.s4u.Mailbox.get
      .. javamethod:: org.simgrid.s4u.Mailbox.get_async
      .. javamethod:: org.simgrid.s4u.Mailbox.get_init
      .. javamethod:: org.simgrid.s4u.Mailbox.listen
      .. javamethod:: org.simgrid.s4u.Mailbox.ready

Receiving actor
---------------

See :ref:`s4u_receiving_actor`.

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Mailbox::get_receiver
      .. doxygenfunction:: simgrid::s4u::Mailbox::set_receiver(ActorPtr actor)
      .. doxygenfunction:: simgrid::s4u::Mailbox::listen_from() const

   .. group-tab:: Python

      .. automethod:: simgrid.Mailbox.set_receiver

   .. group-tab:: C

      .. doxygenfunction:: sg_mailbox_set_receiver(const char *alias)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Mailbox.get_receiver
      .. javamethod:: org.simgrid.s4u.Mailbox.set_receiver
      .. javamethod:: org.simgrid.s4u.Mailbox.listen_from

.. _API_s4u_MessageQueue:

=====================
⁣  class MessageQueue
=====================

.. tabs::

   .. group-tab:: C++

      .. doxygenclass:: simgrid::s4u::MessageQueue

   .. group-tab:: Java

      .. javaclass:: org.simgrid.s4u.MessageQueue

   .. group-tab:: Python

      .. autoclass:: simgrid.MessageQueue

Unlike :ref:`mailboxes <API_s4u_Mailbox>`, message queues do not involve any network communication: the messages
(:ref:`Mess <API_s4u_Mess>` activities) are delivered as soon as both the sender and the receiver are ready, without
consuming any resource. They are useful to model control messages, or the interactions between actors located on the
same host.

Basic management
----------------

.. tabs::

   .. group-tab:: C++

      .. code-block:: C++

         #include <simgrid/s4u/MessageQueue.hpp>

      As with mailboxes, there is no MessageQueuePtr type: message queues are internal objects of the simulation
      engine, that are never destroyed before the end of the simulation.

      .. doxygenfunction:: simgrid::s4u::MessageQueue::by_name(const std::string &name)

   .. group-tab:: Java

      .. code-block:: Java

         import org.simgrid.s4u.MessageQueue;

      .. javamethod:: org.simgrid.s4u.Engine.message_queue_by_name

   .. group-tab:: Python

      .. code-block:: Python

         from simgrid import Engine, MessageQueue

      .. automethod:: simgrid.MessageQueue.by_name

Querying info
-------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::MessageQueue::get_cname
      .. doxygenfunction:: simgrid::s4u::MessageQueue::get_name
      .. doxygenfunction:: simgrid::s4u::MessageQueue::empty
      .. doxygenfunction:: simgrid::s4u::MessageQueue::size
      .. doxygenfunction:: simgrid::s4u::MessageQueue::front

   .. group-tab:: Python

      .. autoattribute:: simgrid.MessageQueue.name
      .. autoattribute:: simgrid.MessageQueue.empty
      .. autoattribute:: simgrid.MessageQueue.size

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.MessageQueue.get_name
      .. javamethod:: org.simgrid.s4u.MessageQueue.empty
      .. javamethod:: org.simgrid.s4u.MessageQueue.size

Sending data
------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::MessageQueue::put(void *payload)
      .. doxygenfunction:: simgrid::s4u::MessageQueue::put(void *payload, double timeout)
      .. doxygenfunction:: simgrid::s4u::MessageQueue::put_async(void *payload)
      .. doxygenfunction:: simgrid::s4u::MessageQueue::put_init()
      .. doxygenfunction:: simgrid::s4u::MessageQueue::put_init(void *payload)

   .. group-tab:: Python

      .. automethod:: simgrid.MessageQueue.put
      .. automethod:: simgrid.MessageQueue.put_async
      .. automethod:: simgrid.MessageQueue.put_init

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.MessageQueue.put
      .. javamethod:: org.simgrid.s4u.MessageQueue.put_async
      .. javamethod:: org.simgrid.s4u.MessageQueue.put_init

Receiving data
--------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::MessageQueue::get()
      .. doxygenfunction:: simgrid::s4u::MessageQueue::get(double timeout)
      .. doxygenfunction:: simgrid::s4u::MessageQueue::get_async()
      .. doxygenfunction:: simgrid::s4u::MessageQueue::get_async(T **data)
      .. doxygenfunction:: simgrid::s4u::MessageQueue::get_init()

   .. group-tab:: Python

      .. automethod:: simgrid.MessageQueue.get
      .. automethod:: simgrid.MessageQueue.get_async
      .. automethod:: simgrid.MessageQueue.get_init

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.MessageQueue.get_async
      .. javamethod:: org.simgrid.s4u.MessageQueue.get_init

.. _API_s4u_Resource:

=========
Resources
=========

.. _API_s4u_Disk:

=============
⁣  class Disk
=============

.. tabs::

   .. group-tab:: C++

      .. doxygenclass:: simgrid::s4u::Disk

   .. group-tab:: Java

      .. javaclass:: org.simgrid.s4u.Disk

   .. group-tab:: Python

      .. autoclass:: simgrid.Disk

   .. group-tab:: C

      .. doxygentypedef:: sg_disk_t
      .. doxygentypedef:: const_sg_disk_t

Basic management
----------------

.. tabs::

   .. group-tab:: C++

      .. code-block:: C++

         #include <simgrid/s4u/Disk.hpp>

      Note that there is no DiskPtr type and that you cannot use the RAII
      idiom on disks because SimGrid does not allow (yet) to create nor
      destroy resources once the simulation is started.

      .. doxygenfunction:: simgrid::s4u::Disk::seal()
      .. doxygenfunction:: simgrid::s4u::Disk::turn_on()
      .. doxygenfunction:: simgrid::s4u::Disk::turn_off()
      .. doxygenfunction:: simgrid::s4u::Disk::is_on() const

   .. group-tab:: Python

      .. code:: Python

         from simgrid import Disk

      .. automethod:: simgrid.Disk.seal
      .. automethod:: simgrid.Disk.turn_on
      .. automethod:: simgrid.Disk.turn_off

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Disk.seal


Querying info
-------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Disk::get_cname() const
      .. doxygenfunction:: simgrid::s4u::Disk::get_host() const
      .. doxygenfunction:: simgrid::s4u::Disk::get_name() const
      .. doxygenfunction:: simgrid::s4u::Disk::set_host(s4u::Host* host)
      .. doxygenfunction:: simgrid::s4u::Disk::get_data
      .. doxygenfunction:: simgrid::s4u::Disk::set_data


   .. group-tab:: Python

      .. autoattribute:: simgrid.Disk.name
      .. autoattribute:: simgrid.Disk.host

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Disk.get_host
      .. javamethod:: org.simgrid.s4u.Disk.get_name
      .. javamethod:: org.simgrid.s4u.Disk.set_host
      .. javamethod:: org.simgrid.s4u.Disk.get_data
      .. javamethod:: org.simgrid.s4u.Disk.set_data


Performance
-----------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Disk::get_read_bandwidth() const
      .. doxygenfunction:: simgrid::s4u::Disk::get_write_bandwidth() const
      .. doxygenfunction:: simgrid::s4u::Disk::set_read_bandwidth(double read_bw)
      .. doxygenfunction:: simgrid::s4u::Disk::set_write_bandwidth(double write_bw)
      .. doxygenfunction:: simgrid::s4u::Disk::set_readwrite_bandwidth(double bw)
      .. doxygenfunction:: simgrid::s4u::Disk::set_factor_cb

   .. group-tab:: Python

      .. autoattribute:: simgrid.Disk.read_bandwidth
      .. autoattribute:: simgrid.Disk.write_bandwidth

   .. group-tab:: C

      .. doxygenfunction:: sg_disk_read_bandwidth(const_sg_disk_t disk)
      .. doxygenfunction:: sg_disk_write_bandwidth(const_sg_disk_t disk)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Disk.get_read_bandwidth
      .. javamethod:: org.simgrid.s4u.Disk.get_write_bandwidth
      .. javamethod:: org.simgrid.s4u.Disk.set_read_bandwidth
      .. javamethod:: org.simgrid.s4u.Disk.set_write_bandwidth
      .. javamethod:: org.simgrid.s4u.Disk.set_readwrite_bandwidth

Model policy
------------

.. tabs::

   .. group-tab:: C++

      .. doxygenenum:: simgrid::s4u::Disk::SharingPolicy

      .. doxygenfunction:: simgrid::s4u::Disk::get_sharing_policy
      .. doxygenfunction:: simgrid::s4u::Disk::set_sharing_policy

      .. doxygenfunction:: simgrid::s4u::Disk::get_concurrency_limit() const
      .. doxygenfunction:: simgrid::s4u::Disk::set_concurrency_limit(int limit)

   .. group-tab:: Python

      .. autoattribute:: simgrid.Disk.concurrency_limit
      .. automethod:: simgrid.Disk.set_sharing_policy
      .. autoclass:: simgrid.Disk.SharingPolicy

   .. group-tab:: C

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Disk.get_sharing_policy
      .. javamethod:: org.simgrid.s4u.Disk.get_concurrency_limit
      .. javamethod:: org.simgrid.s4u.Disk.set_concurrency_limit

User data and properties
------------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Disk::get_properties() const
      .. doxygenfunction:: simgrid::s4u::Disk::get_property(const std::string &key) const
      .. doxygenfunction:: simgrid::s4u::Disk::set_property(const std::string &key, const std::string &value)

   .. group-tab:: Python

      .. autoattribute:: simgrid.Disk.data

      See also :ref:`the attributes provided by the file system plugin <plugin_filesystem>`.

   .. group-tab:: C

      .. doxygenfunction:: sg_disk_get_data(const_sg_disk_t disk)
      .. doxygenfunction:: sg_disk_set_data(sg_disk_t disk, void *data)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Disk.get_property
      .. javamethod:: org.simgrid.s4u.Disk.set_property

I/O operations
--------------

.. tabs::

   .. group-tab:: C++

      .. doxygenenum:: simgrid::s4u::Disk::Operation
      .. doxygenfunction:: simgrid::s4u::Disk::io_init(sg_size_t size, s4u::Io::OpType type) const
      .. doxygenfunction:: simgrid::s4u::Disk::read(sg_size_t size) const
      .. doxygenfunction:: simgrid::s4u::Disk::read_async(sg_size_t size) const
      .. doxygenfunction:: simgrid::s4u::Disk::write(sg_size_t size) const
      .. doxygenfunction:: simgrid::s4u::Disk::write_async(sg_size_t size) const

   .. group-tab:: Python

      .. autoclass:: simgrid.Disk.Operation

      .. automethod:: simgrid.Disk.io_init
      .. automethod:: simgrid.Disk.read
      .. automethod:: simgrid.Disk.read_async
      .. automethod:: simgrid.Disk.write
      .. automethod:: simgrid.Disk.write_async

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Disk.io_init
      .. javamethod:: org.simgrid.s4u.Disk.read
      .. javamethod:: org.simgrid.s4u.Disk.read_async
      .. javamethod:: org.simgrid.s4u.Disk.write
      .. javamethod:: org.simgrid.s4u.Disk.write_async

Signals
-------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Disk::on_creation_cb
      .. doxygenfunction:: simgrid::s4u::Disk::on_onoff_cb
      .. doxygenfunction:: simgrid::s4u::Disk::on_destruction_cb
      .. doxygenfunction:: simgrid::s4u::Disk::on_read_bandwidth_change_cb
      .. doxygenfunction:: simgrid::s4u::Disk::on_write_bandwidth_change_cb
      .. doxygenfunction:: simgrid::s4u::Disk::on_this_onoff_cb
      .. doxygenfunction:: simgrid::s4u::Disk::on_this_destruction_cb
      .. doxygenfunction:: simgrid::s4u::Disk::on_this_read_bandwidth_change_cb
      .. doxygenfunction:: simgrid::s4u::Disk::on_this_write_bandwidth_change_cb
      .. doxygenfunction:: simgrid::s4u::Disk::on_io_state_change_cb

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Disk.on_onoff_cb
      .. javamethod:: org.simgrid.s4u.Disk.on_destruction_cb
      .. javamethod:: org.simgrid.s4u.Disk.on_read_bandwidth_change_cb
      .. javamethod:: org.simgrid.s4u.Disk.on_write_bandwidth_change_cb
      .. javamethod:: org.simgrid.s4u.Disk.on_this_onoff_cb
      .. javamethod:: org.simgrid.s4u.Disk.on_this_destruction_cb
      .. javamethod:: org.simgrid.s4u.Disk.on_this_read_bandwidth_change_cb
      .. javamethod:: org.simgrid.s4u.Disk.on_this_write_bandwidth_change_cb

.. _API_s4u_Host:

=============
⁣  class Host
=============

.. tabs::

   .. group-tab:: C++

      .. doxygenclass:: simgrid::s4u::Host

   .. group-tab:: Java

      .. javaclass:: org.simgrid.s4u.Host

   .. group-tab:: Python

      .. autoclass:: simgrid.Host

Basic management
----------------

.. tabs::

   .. group-tab:: C++

      .. code-block:: C++

         #include <simgrid/s4u/Host.hpp>

      Note that there is no HostPtr type, and that you cannot use the RAII
      idiom on hosts because SimGrid does not allow (yet) to create nor
      destroy resources once the simulation is started.

      .. doxygenfunction:: simgrid::s4u::Host::destroy()
      .. doxygenfunction:: simgrid::s4u::Host::seal()

   .. group-tab:: Python

      .. code:: Python

         from simgrid import Host

      .. automethod:: simgrid.Host.seal

   .. group-tab:: C

      .. code:: C

         #include <simgrid/host.h>

      .. doxygentypedef:: sg_host_t
      .. cpp:type:: const s4u_Host* const_sg_host_t

         Pointer to a constant host object.

Creating actors and VMs
------------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Host::add_actor(const std::string& name, const std::function<void()>& code)
      .. doxygenfunction:: simgrid::s4u::Host::create_vm(const std::string& name, int core_amount)
      .. doxygenfunction:: simgrid::s4u::Host::create_vm(const std::string& name, int core_amount, size_t ramsize)

   .. group-tab:: Python

      .. automethod:: simgrid.Host.add_actor
      .. automethod:: simgrid.Host.create_vm

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Host.add_actor
      .. javamethod:: org.simgrid.s4u.Host.create_vm

Retrieving hosts
----------------

.. tabs::

   .. group-tab:: C++

      See also :cpp:func:`simgrid::s4u::Engine::get_all_hosts`.

      .. doxygenfunction:: simgrid::s4u::Host::by_name(const std::string &name)
      .. doxygenfunction:: simgrid::s4u::Host::by_name_or_null(const std::string &name)
      .. doxygenfunction:: simgrid::s4u::Host::current()

   .. group-tab:: Python

      See also :py:attr:`simgrid.Engine.all_hosts`.

      .. automethod:: simgrid.Host.by_name
      .. automethod:: simgrid.Host.by_name_or_null
      .. automethod:: simgrid.Host.current

   .. group-tab:: C

      .. doxygenfunction:: sg_host_by_name(const char *name)
      .. doxygenfunction:: sg_host_count()
      .. doxygenfunction:: sg_host_list()

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Host.current

Modifying characteristics
-------------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Host::set_core_count(int core_count)
      .. doxygenfunction:: simgrid::s4u::Host::set_coordinates(const std::string& coords)
      .. doxygenfunction:: simgrid::s4u::Host::set_sharing_policy
      .. doxygenfunction:: simgrid::s4u::Host::set_concurrency_limit(int limit)
      .. doxygenfunction:: simgrid::s4u::Host::set_cpu_factor_cb

   .. group-tab:: Python

      .. autoattribute:: simgrid.Host.core_count
         :noindex:
      .. automethod:: simgrid.Host.set_coordinates
      .. automethod:: simgrid.Host.set_sharing_policy
      .. autoclass:: simgrid.Host.SharingPolicy
      .. autoattribute:: simgrid.Host.concurrency_limit
      .. automethod:: simgrid.Host.set_cpu_factor_cb

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Host.set_concurrency_limit
      .. javamethod:: org.simgrid.s4u.Host.set_cpu_factor_cb

Querying info
-------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Host::get_cname() const
      .. doxygenfunction:: simgrid::s4u::Host::get_core_count() const
      .. doxygenfunction:: simgrid::s4u::Host::get_name() const
      .. doxygenfunction:: simgrid::s4u::Host::get_available_speed() const
      .. doxygenfunction:: simgrid::s4u::Host::get_load() const
      .. doxygenfunction:: simgrid::s4u::Host::get_speed() const
      .. doxygenfunction:: simgrid::s4u::Host::get_concurrency_limit() const
      .. doxygenfunction:: simgrid::s4u::Host::get_data
      .. doxygenfunction:: simgrid::s4u::Host::set_data

   .. group-tab:: Python

      .. autoattribute:: simgrid.Host.name
      .. autoattribute:: simgrid.Host.core_count
      .. autoattribute:: simgrid.Host.load
      .. autoattribute:: simgrid.Host.speed
      .. autoattribute:: simgrid.Host.available_speed

   .. group-tab:: C

      .. doxygenfunction:: sg_host_core_count(const_sg_host_t host)
      .. doxygenfunction:: sg_host_get_name(const_sg_host_t host)
      .. doxygenfunction:: sg_host_get_load(const_sg_host_t host)
      .. doxygenfunction:: sg_host_get_speed(const_sg_host_t host)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Host.get_core_count
      .. javamethod:: org.simgrid.s4u.Host.get_name
      .. javamethod:: org.simgrid.s4u.Host.get_load
      .. javamethod:: org.simgrid.s4u.Host.get_speed
      .. javamethod:: org.simgrid.s4u.Host.get_data
      .. javamethod:: org.simgrid.s4u.Host.set_data

User data and properties
------------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Host::get_properties() const
      .. doxygenfunction:: simgrid::s4u::Host::get_property(const std::string &key) const
      .. doxygenfunction:: simgrid::s4u::Host::set_properties(const std::unordered_map< std::string, std::string > &properties)
      .. doxygenfunction:: simgrid::s4u::Host::set_property(const std::string &key, const std::string &value)

   .. group-tab:: Python

      .. automethod:: simgrid.Host.get_properties
      .. automethod:: simgrid.Host.get_property
      .. automethod:: simgrid.Host.set_properties
      .. automethod:: simgrid.Host.set_property

   .. group-tab:: C

      .. doxygenfunction:: sg_host_set_property_value(sg_host_t host, const char *name, const char *value)
      .. doxygenfunction:: sg_host_get_property_names(const_sg_host_t host, int* size)
      .. doxygenfunction:: sg_host_get_property_value(const_sg_host_t host, const char *name)
      .. doxygenfunction:: sg_host_extension_create(void(*deleter)(void *))
      .. doxygenfunction:: sg_host_extension_get(const_sg_host_t host, size_t rank)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Host.get_property
      .. javamethod:: org.simgrid.s4u.Host.get_properties_names

Retrieving components
---------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Host::get_actor_count() const
      .. doxygenfunction:: simgrid::s4u::Host::get_all_actors() const
      .. doxygenfunction:: simgrid::s4u::Host::get_disks() const
      .. doxygenfunction:: simgrid::s4u::Host::get_disk_by_name(const std::string& name) const

   .. group-tab:: Python

      .. autoattribute:: simgrid.Host.all_actors
      .. autoattribute:: simgrid.Host.actor_count
      .. automethod:: simgrid.Host.get_disks
      .. automethod:: simgrid.Host.get_disk_by_name

   .. group-tab:: C

      .. doxygenfunction:: sg_host_get_actors(const_sg_host_t host, int* size)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Host.get_disks

On/Off
------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Host::is_on() const
      .. doxygenfunction:: simgrid::s4u::Host::turn_off()
      .. doxygenfunction:: simgrid::s4u::Host::turn_on()

   .. group-tab:: Python

      .. autoattribute:: simgrid.Host.is_on

   .. group-tab:: C

      .. doxygenfunction:: sg_host_is_on(const_sg_host_t host)
      .. doxygenfunction:: sg_host_turn_off(sg_host_t host)
      .. doxygenfunction:: sg_host_turn_on(sg_host_t host)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Host.is_on
      .. javamethod:: org.simgrid.s4u.Host.turn_off
      .. javamethod:: org.simgrid.s4u.Host.turn_on

.. _API_s4u_Host_dvfs:

DVFS
----

See also the :ref:`relevant examples <s4u_ex_dvfs>`.

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Host::get_pstate() const
      .. doxygenfunction:: simgrid::s4u::Host::get_pstate_count() const
      .. doxygenfunction:: simgrid::s4u::Host::get_pstate_speed(unsigned long pstate_index) const
      .. doxygenfunction:: simgrid::s4u::Host::set_pstate(unsigned long pstate_index)

   .. group-tab:: Python

      .. autoattribute:: simgrid.Host.pstate
      .. autoattribute:: simgrid.Host.pstate_count
      .. automethod:: simgrid.Host.pstate_speed

   .. group-tab:: C

      .. doxygenfunction:: sg_host_get_available_speed(const_sg_host_t host)
      .. doxygenfunction:: sg_host_get_nb_pstates(const_sg_host_t host)
      .. doxygenfunction:: sg_host_get_pstate(const_sg_host_t host)
      .. doxygenfunction:: sg_host_get_pstate_speed(const_sg_host_t host, unsigned long pstate_index)
      .. doxygenfunction:: sg_host_set_pstate(sg_host_t host, unsigned long pstate)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Host.get_pstate
      .. javamethod:: org.simgrid.s4u.Host.get_pstate_count
      .. javamethod:: org.simgrid.s4u.Host.get_pstate_speed
      .. javamethod:: org.simgrid.s4u.Host.set_pstate

Energy
------

These functions are provided by the energy plugin (see :ref:`plugin_host_energy`).

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: sg_host_energy_plugin_init()
      .. doxygenfunction:: sg_host_get_consumed_energy(const_sg_host_t host)
      .. doxygenfunction:: sg_host_get_wattmin_at(const_sg_host_t host, int pstate)
      .. doxygenfunction:: sg_host_get_wattmax_at(const_sg_host_t host, int pstate)

   .. group-tab:: Python

      .. autofunction:: simgrid.sg_host_energy_plugin_init
      .. autoattribute:: simgrid.Host.consumed_energy
      .. automethod:: simgrid.Host.wattmin_at
      .. automethod:: simgrid.Host.wattmax_at

   .. group-tab:: C

      .. doxygenfunction:: sg_host_energy_plugin_init()
      .. doxygenfunction:: sg_host_get_consumed_energy(const_sg_host_t host)
      .. doxygenfunction:: sg_host_get_wattmin_at(const_sg_host_t host, int pstate)
      .. doxygenfunction:: sg_host_get_wattmax_at(const_sg_host_t host, int pstate)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Engine.plugin_host_energy_init
      .. javamethod:: org.simgrid.s4u.Host.get_consumed_energy
      .. javamethod:: org.simgrid.s4u.Host.get_wattmin_at
      .. javamethod:: org.simgrid.s4u.Host.get_wattmax_at

Dynamic profiles
----------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Host::set_speed_profile(kernel::profile::Profile *p)
      .. doxygenfunction:: simgrid::s4u::Host::set_state_profile(kernel::profile::Profile *p)

   .. group-tab:: Python

      .. automethod:: simgrid.Host.set_speed_profile
      .. automethod:: simgrid.Host.set_state_profile

Execution
---------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Host::exec_async
      .. doxygenfunction:: simgrid::s4u::Host::exec_init(double flops_amounts) const
      .. doxygenfunction:: simgrid::s4u::Host::execute(double flops) const
      .. doxygenfunction:: simgrid::s4u::Host::execute(double flops, double priority) const

   .. group-tab:: Python

      .. automethod:: simgrid.Host.exec_async
      .. automethod:: simgrid.Host.exec_init

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Host.exec_async
      .. javamethod:: org.simgrid.s4u.Host.exec_init

Disks
-----

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Host::add_disk(const std::string &name, const std::string &read_bandwidth, const std::string &write_bandwidth)
      .. doxygenfunction:: simgrid::s4u::Host::add_disk(const std::string &name, double read_bandwidth, double write_bandwidth)
      .. doxygenfunction:: simgrid::s4u::Host::remove_disk(const std::string &disk_name)

   .. group-tab:: Python

      .. automethod:: simgrid.Host.add_disk

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Host.add_disk

Platform and routing
--------------------

You can also start direct communications between two arbitrary hosts
using :cpp:func:`Comm::sendto() <simgrid::s4u::Comm::sendto()>`.

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Host::get_englobing_zone() const
      .. doxygenfunction:: simgrid::s4u::Host::get_netpoint() const
      .. doxygenfunction:: simgrid::s4u::Host::route_to(const Host *dest, std::vector< Link * > &links, double *latency) const
      .. doxygenfunction:: simgrid::s4u::Host::route_to(const Host *dest, std::vector< kernel::resource::StandardLinkImpl * > &links, double *latency) const

   .. group-tab:: Python

      .. autoattribute:: simgrid.Host.netpoint

      .. automethod:: simgrid.Host.route_to

   .. group-tab:: C

      .. doxygenfunction:: sg_host_get_route_links(const_sg_host_t from, const_sg_host_t to, int* size)
      .. doxygenfunction:: sg_host_get_route_bandwidth(const_sg_host_t from, const_sg_host_t to)
      .. doxygenfunction:: sg_host_get_route_latency(const_sg_host_t from, const_sg_host_t to)
      .. doxygenfunction:: sg_host_sendto(sg_host_t from, sg_host_t to, double byte_amount)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Host.route_links_to
      .. javamethod:: org.simgrid.s4u.Host.route_latency_to
      .. javamethod:: org.simgrid.s4u.Comm.sendto_async
      .. javamethod:: org.simgrid.s4u.Comm.sendto_init

Signals
-------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Host::on_creation_cb
      .. doxygenfunction:: simgrid::s4u::Host::on_onoff_cb
      .. doxygenfunction:: simgrid::s4u::Host::on_destruction_cb
      .. doxygenfunction:: simgrid::s4u::Host::on_speed_change_cb
      .. doxygenfunction:: simgrid::s4u::Host::on_this_onoff_cb
      .. doxygenfunction:: simgrid::s4u::Host::on_this_destruction_cb
      .. doxygenfunction:: simgrid::s4u::Host::on_this_speed_change_cb
      .. doxygenfunction:: simgrid::s4u::Host::on_exec_state_change_cb

.. _API_s4u_Link:

=============
⁣  class Link
=============

.. tabs::

   .. group-tab:: C++

      .. doxygenclass:: simgrid::s4u::Link
      .. doxygenclass:: simgrid::s4u::SplitDuplexLink
      .. doxygenclass:: simgrid::s4u::LinkInRoute

   .. group-tab:: Java

      .. javaclass:: org.simgrid.s4u.Link

   .. group-tab:: Python

      .. autoclass:: simgrid.Link

Basic management
----------------

.. tabs::

   .. group-tab:: C++

      .. code-block:: C++

         #include <simgrid/s4u/Link.hpp>

      Note that there is no LinkPtr type and that you cannot use the RAII
      idiom on hosts because SimGrid does not allow (yet) to create nor
      destroy resources once the simulation is started.

      .. doxygenfunction:: simgrid::s4u::Link::seal()

   .. group-tab:: Python

      .. code:: Python

         from simgrid import Link

      .. automethod:: simgrid.Link.seal

   .. group-tab:: C

      .. code:: C

         #include <simgrid/link.h>

      .. doxygentypedef:: sg_link_t
      .. doxygentypedef:: const_sg_link_t

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Link.seal

Retrieving links
----------------

.. tabs::

   .. group-tab:: C++

      See also :cpp:func:`simgrid::s4u::Engine::get_all_links`.

      .. doxygenfunction:: simgrid::s4u::Link::by_name(const std::string &name)
      .. doxygenfunction:: simgrid::s4u::Link::by_name_or_null(const std::string &name)

   .. group-tab:: Python

      See also :py:attr:`simgrid.Engine.all_links`.

      .. automethod:: simgrid.Link.by_name
      .. automethod:: simgrid.Link.by_name_or_null

   .. group-tab:: C

      .. doxygenfunction:: sg_link_by_name(const char *name)
      .. doxygenfunction:: sg_link_count()
      .. doxygenfunction:: sg_link_list()

Querying info
--------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Link::get_cname() const
      .. doxygenfunction:: simgrid::s4u::Link::get_name() const
      .. doxygenfunction:: simgrid::s4u::Link::get_load() const
      .. doxygenfunction:: simgrid::s4u::Link::is_used() const

   .. group-tab:: Python

      .. autoattribute:: simgrid.Link.name
      .. autoattribute:: simgrid.Link.load
      .. autoattribute:: simgrid.Link.is_used

   .. group-tab:: C

      .. doxygenfunction:: sg_link_get_name(const_sg_link_t link)
      .. doxygenfunction:: sg_link_is_shared(const_sg_link_t link)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Link.get_name
      .. javamethod:: org.simgrid.s4u.Link.get_load
      .. javamethod:: org.simgrid.s4u.Link.is_used

Performance
-----------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Link::get_bandwidth() const
      .. doxygenfunction:: simgrid::s4u::Link::get_latency() const
      .. doxygenfunction:: simgrid::s4u::Link::set_bandwidth(double value)
      .. doxygenfunction:: simgrid::s4u::Link::set_latency(double value)
      .. doxygenfunction:: simgrid::s4u::Link::set_latency(const std::string& value)

   .. group-tab:: Python

      .. autoattribute:: simgrid.Link.bandwidth
      .. autoattribute:: simgrid.Link.latency
      .. automethod:: simgrid.Link.set_bandwidth
      .. automethod:: simgrid.Link.set_latency

   .. group-tab:: C

      .. doxygenfunction:: sg_link_get_bandwidth(const_sg_link_t link)
      .. doxygenfunction:: sg_link_get_latency(const_sg_link_t link)
      .. doxygenfunction:: sg_link_set_bandwidth(sg_link_t link, double value)
      .. doxygenfunction:: sg_link_set_latency(sg_link_t link, double value)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Link.get_bandwidth
      .. javamethod:: org.simgrid.s4u.Link.get_latency
      .. javamethod:: org.simgrid.s4u.Link.set_bandwidth
      .. javamethod:: org.simgrid.s4u.Link.set_latency

Model policy
------------

.. tabs::

   .. group-tab:: C++

      .. doxygenenum:: simgrid::s4u::Link::SharingPolicy

      .. doxygenfunction:: simgrid::s4u::Link::get_sharing_policy() const
      .. doxygenfunction:: simgrid::s4u::Link::set_sharing_policy

      .. doxygenfunction:: simgrid::s4u::Link::get_concurrency_limit() const
      .. doxygenfunction:: simgrid::s4u::Link::set_concurrency_limit(int limit)
      .. doxygenfunction:: simgrid::s4u::Link::is_shared() const

   .. group-tab:: Python

      .. autoattribute:: simgrid.Link.concurrency_limit
      .. automethod:: simgrid.Link.set_concurrency_limit
      .. automethod:: simgrid.Link.get_sharing_policy
      .. automethod:: simgrid.Link.set_sharing_policy
      .. autoclass:: simgrid.Link.SharingPolicy

   .. group-tab:: C

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Link.get_sharing_policy
      .. javamethod:: org.simgrid.s4u.Link.get_concurrency_limit
      .. javamethod:: org.simgrid.s4u.Link.set_concurrency_limit
      .. javamethod:: org.simgrid.s4u.Link.is_shared


LinkInRoute
-----------

``LinkInRoute`` wraps a link together with the direction (``UP``/``DOWN``) it is used in a given route.

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::LinkInRoute::get_direction() const
      .. doxygenfunction:: simgrid::s4u::LinkInRoute::get_link() const

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.LinkInRoute.get_direction
      .. javamethod:: org.simgrid.s4u.LinkInRoute.get_link


User data and properties
------------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Link::get_property(const std::string &key) const
      .. doxygenfunction:: simgrid::s4u::Link::get_properties() const
      .. doxygenfunction:: simgrid::s4u::Link::set_property(const std::string &key, const std::string &value)
      .. doxygenfunction:: simgrid::s4u::Link::set_properties(const std::unordered_map< std::string, std::string > &properties)

   .. group-tab:: Python

      .. automethod:: simgrid.Link.get_property
      .. automethod:: simgrid.Link.get_properties
      .. automethod:: simgrid.Link.set_property
      .. automethod:: simgrid.Link.set_properties

   .. group-tab:: C

      .. doxygenfunction:: sg_link_get_data(const_sg_link_t link)
      .. doxygenfunction:: sg_link_set_data(sg_link_t link, void *data)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Link.get_property
      .. javamethod:: org.simgrid.s4u.Link.set_property

On/Off
------

.. tabs::

   .. group-tab:: C++

      See also :cpp:func:`simgrid::s4u::Link::set_state_profile`.

      .. doxygenfunction:: simgrid::s4u::Link::is_on() const
      .. doxygenfunction:: simgrid::s4u::Link::turn_off()
      .. doxygenfunction:: simgrid::s4u::Link::turn_on()

   .. group-tab:: Python

      See also :py:func:`simgrid.Link.set_state_profile`.

      .. automethod:: simgrid.Link.is_on
      .. automethod:: simgrid.Link.turn_off
      .. automethod:: simgrid.Link.turn_on

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Link.is_on
      .. javamethod:: org.simgrid.s4u.Link.turn_off
      .. javamethod:: org.simgrid.s4u.Link.turn_on

Dynamic profiles
----------------

See :ref:`howto_churn` for more details.

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Link::set_bandwidth_profile(kernel::profile::Profile *profile)
      .. doxygenfunction:: simgrid::s4u::Link::set_latency_profile(kernel::profile::Profile *profile)
      .. doxygenfunction:: simgrid::s4u::Link::set_state_profile(kernel::profile::Profile *profile)

   .. group-tab:: Python

      .. automethod:: simgrid.Link.set_bandwidth_profile
      .. automethod:: simgrid.Link.set_latency_profile
      .. automethod:: simgrid.Link.set_state_profile

WIFI links
----------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Link::set_host_wifi_rate

   .. group-tab:: Python

      .. automethod:: simgrid.Link.set_host_wifi_rate

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Link.set_host_wifi_rate

Energy
------

These functions are provided by the link energy plugin (see :ref:`plugin_link_energy`).

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: sg_link_energy_plugin_init()
      .. doxygenfunction:: sg_link_get_consumed_energy(const_sg_link_t link)

   .. group-tab:: Python

      .. autofunction:: simgrid.sg_link_energy_plugin_init
         :noindex:
      .. autoattribute:: simgrid.Link.consumed_energy

   .. group-tab:: C

      .. doxygenfunction:: sg_link_energy_plugin_init()
      .. doxygenfunction:: sg_link_get_consumed_energy(const_sg_link_t link)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Engine.plugin_link_energy_init
      .. javamethod:: org.simgrid.s4u.Link.get_consumed_energy

Signals
-------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Link::on_creation_cb
      .. doxygenfunction:: simgrid::s4u::Link::on_onoff_cb
      .. doxygenfunction:: simgrid::s4u::Link::on_destruction_cb
      .. doxygenfunction:: simgrid::s4u::Link::on_bandwidth_change_cb
      .. doxygenfunction:: simgrid::s4u::Link::on_this_onoff_cb
      .. doxygenfunction:: simgrid::s4u::Link::on_this_destruction_cb
      .. doxygenfunction:: simgrid::s4u::Link::on_this_bandwidth_change_cb
      .. doxygenfunction:: simgrid::s4u::Link::on_communication_state_change_cb

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Link.on_onoff_cb
      .. javamethod:: org.simgrid.s4u.Link.on_destruction_cb
      .. javamethod:: org.simgrid.s4u.Link.on_bandwidth_change_cb
      .. javamethod:: org.simgrid.s4u.Link.on_this_onoff_cb
      .. javamethod:: org.simgrid.s4u.Link.on_this_destruction_cb
      .. javamethod:: org.simgrid.s4u.Link.on_this_bandwidth_change_cb

.. _API_s4u_NetZone:

================
⁣  class NetZone
================

.. tabs::

   .. group-tab:: C++

      .. doxygenclass:: simgrid::s4u::NetZone

   .. group-tab:: Java

      .. javaclass:: org.simgrid.s4u.NetZone

   .. group-tab:: Python

      .. autoclass:: simgrid.NetZone

Basic management
----------------

.. tabs::

   .. group-tab:: C++

      .. code-block:: C++

         #include <simgrid/s4u/NetZone.hpp>

      Note that there is no NetZonePtr type and that you cannot use the RAII
      idiom on network zones because SimGrid does not allow (yet) to create nor
      destroy resources once the simulation is started.

      .. doxygenfunction:: simgrid::s4u::NetZone::seal

   .. group-tab:: Python

      .. code:: Python

         from simgrid import NetZone

      .. automethod:: simgrid.NetZone.seal

   .. group-tab:: C

      .. code:: C

         #include <simgrid/zone.h>

      .. doxygentypedef:: sg_netzone_t
      .. cpp:type:: const s4u_NetZone* const_sg_netzone_t

         Pointer to a constant network zone object.

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.NetZone.seal

Retrieving zones
----------------

.. tabs::

   .. group-tab:: C++

      See :cpp:func:`simgrid::s4u::Engine::get_netzone_root`,
      :cpp:func:`simgrid::s4u::Engine::netzone_by_name_or_null` and
      :cpp:func:`simgrid::s4u::Engine::get_filtered_netzones`.

   .. group-tab:: C

      .. doxygenfunction:: sg_zone_get_by_name(const char *name)
      .. doxygenfunction:: sg_zone_get_root()

Querying info
--------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::NetZone::get_cname() const
      .. doxygenfunction:: simgrid::s4u::NetZone::get_name() const
      .. doxygenfunction:: simgrid::s4u::NetZone::get_netpoint

   .. group-tab:: Python

      .. autoattribute:: simgrid.NetZone.name
      .. autoattribute:: simgrid.NetZone.netpoint

   .. group-tab:: C

      .. doxygenfunction:: sg_zone_get_name(const_sg_netzone_t zone)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.NetZone.get_name

User data and properties
------------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::NetZone::get_properties() const
      .. doxygenfunction:: simgrid::s4u::NetZone::get_property(const std::string &key) const
      .. doxygenfunction:: simgrid::s4u::NetZone::set_property(const std::string &key, const std::string &value)

   .. group-tab:: Python

      .. automethod:: simgrid.NetZone.set_property
      .. automethod:: simgrid.NetZone.get_property
      .. automethod:: simgrid.NetZone.get_properties


   .. group-tab:: C

      .. doxygenfunction:: sg_zone_get_property_value(const_sg_netzone_t as, const char *name)
      .. doxygenfunction:: sg_zone_set_property_value(sg_netzone_t netzone, const char *name, const char *value)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.NetZone.get_property
      .. javamethod:: org.simgrid.s4u.NetZone.set_property

Retrieving components
---------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::NetZone::get_all_hosts() const
      .. doxygenfunction:: simgrid::s4u::NetZone::get_host_count() const

   .. group-tab:: Python

      .. autoattribute:: simgrid.NetZone.all_hosts
      .. autoattribute:: simgrid.NetZone.host_count

   .. group-tab:: C

      .. doxygenfunction:: sg_zone_get_all_hosts(const_sg_netzone_t zone, int *size)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.NetZone.get_all_hosts
      .. javamethod:: org.simgrid.s4u.NetZone.get_host_count

Routing data
------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::NetZone::add_component(kernel::routing::NetPoint *elm)
      .. doxygenfunction:: simgrid::s4u::NetZone::add_route(const Host *src, const Host *dst, const std::vector< LinkInRoute > &link_list, bool symmetrical=true)
      .. doxygenfunction:: simgrid::s4u::NetZone::add_route(const Host *src, const Host *dst, const std::vector< const Link * > &links)
      .. doxygenfunction:: simgrid::s4u::NetZone::add_route(const NetZone *src, const NetZone *dst, const std::vector< LinkInRoute > &link_list, bool symmetrical=true)
      .. doxygenfunction:: simgrid::s4u::NetZone::add_route(const NetZone *src, const NetZone *dst, const std::vector< const Link * > &links)
      .. doxygenfunction:: simgrid::s4u::NetZone::add_bypass_route(kernel::routing::NetPoint* src, kernel::routing::NetPoint* dst, kernel::routing::NetPoint* gw_src, kernel::routing::NetPoint* gw_dst, const std::vector<LinkInRoute>& link_list)
      .. doxygenfunction:: simgrid::s4u::NetZone::get_children() const
      .. doxygenfunction:: simgrid::s4u::NetZone::get_parent() const
      .. doxygenfunction:: simgrid::s4u::NetZone::get_gateway() const
      .. doxygenfunction:: simgrid::s4u::NetZone::get_gateway(const std::string& name) const
      .. doxygenfunction:: simgrid::s4u::NetZone::set_gateway(kernel::routing::NetPoint* router)
      .. doxygenfunction:: simgrid::s4u::NetZone::set_gateway(const std::string& name, kernel::routing::NetPoint* router)
      .. doxygenfunction:: simgrid::s4u::NetZone::get_network_model() const

   .. group-tab:: Python

      .. automethod:: simgrid.NetZone.add_component
      .. automethod:: simgrid.NetZone.add_route
      .. automethod:: simgrid.NetZone.add_bypass_route
      .. autoclass:: simgrid.NetPoint
      .. autoclass:: simgrid.LinkInRoute
      .. autoclass:: simgrid.LinkInRoute.Direction
      .. automethod:: simgrid.NetZone.set_gateway
      .. automethod:: simgrid.NetZone.get_children
      .. autoattribute:: simgrid.NetZone.parent

   .. group-tab:: C

      .. doxygenfunction:: sg_zone_get_childs(const_sg_netzone_t zone, int *size)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.NetZone.add_route
      .. javamethod:: org.simgrid.s4u.NetZone.get_children
      .. javamethod:: org.simgrid.s4u.NetZone.get_parent

Signals
-------

.. tabs::

  .. group-tab:: C++

     .. doxygenfunction:: simgrid::s4u::NetZone::on_creation_cb
     .. doxygenfunction:: simgrid::s4u::NetZone::on_seal_cb

  .. group-tab:: Java

     .. javamethod:: org.simgrid.s4u.NetZone.on_seal_cb

Creating resources
------------------

Zones
^^^^^
.. tabs::

  .. group-tab:: C++

     .. doxygenfunction:: simgrid::s4u::NetZone::add_netzone_full
     .. doxygenfunction:: simgrid::s4u::NetZone::add_netzone_empty
     .. doxygenfunction:: simgrid::s4u::NetZone::add_netzone_star
     .. doxygenfunction:: simgrid::s4u::NetZone::add_netzone_dijkstra
     .. doxygenfunction:: simgrid::s4u::NetZone::add_netzone_floyd
     .. doxygenfunction:: simgrid::s4u::NetZone::add_netzone_vivaldi
     .. doxygenfunction:: simgrid::s4u::NetZone::add_netzone_wifi
     .. doxygenfunction:: simgrid::s4u::NetZone::add_netzone_torus(const std::string &name, const std::vector<unsigned long> &dimensions, double bandwidth, double latency, Link::SharingPolicy sharing_policy)
     .. doxygenfunction:: simgrid::s4u::NetZone::add_netzone_torus(const std::string &name, const std::vector<unsigned long> &dimensions, const std::string &bandwidth, const std::string &latency, Link::SharingPolicy sharing_policy)
     .. doxygenfunction:: simgrid::s4u::NetZone::add_netzone_fatTree(const std::string &name, unsigned int n_levels, const std::vector<unsigned int> &down_links, const std::vector<unsigned int> &up_links, const std::vector<unsigned int> &link_counts, double bandwidth, double latency, Link::SharingPolicy sharing_policy)
     .. doxygenfunction:: simgrid::s4u::NetZone::add_netzone_fatTree(const std::string &name, unsigned int n_levels, const std::vector<unsigned int> &down_links, const std::vector<unsigned int> &up_links, const std::vector<unsigned int> &links_counts, const std::string &bandwidth, const std::string &latency, Link::SharingPolicy sharing_policy)
     .. doxygenfunction:: simgrid::s4u::NetZone::add_netzone_dragonfly(const std::string &name, const std::pair<unsigned int, unsigned int> &groups, const std::pair<unsigned int, unsigned int> &chassis, const std::pair<unsigned int, unsigned int> &routers, unsigned int nodes, double bandwidth, double latency, Link::SharingPolicy sharing_policy)
     .. doxygenfunction:: simgrid::s4u::NetZone::add_netzone_dragonfly(const std::string &name, const std::pair<unsigned int, unsigned int> &groups, const std::pair<unsigned int, unsigned int> &chassis, const std::pair<unsigned int, unsigned int> &routers, unsigned int nodes, const std::string &bandwidth, const std::string &latency, Link::SharingPolicy sharing_policy)

  .. group-tab:: Python

     .. automethod:: simgrid.NetZone.add_netzone_full
     .. automethod:: simgrid.NetZone.add_netzone_empty
     .. automethod:: simgrid.NetZone.add_netzone_star
     .. automethod:: simgrid.NetZone.add_netzone_dijkstra
     .. automethod:: simgrid.NetZone.add_netzone_floyd
     .. automethod:: simgrid.NetZone.add_netzone_vivaldi
     .. automethod:: simgrid.NetZone.add_netzone_wifi
     .. automethod:: simgrid.NetZone.add_netzone_torus
     .. automethod:: simgrid.NetZone.add_netzone_fatTree
     .. automethod:: simgrid.NetZone.add_netzone_dragonfly

Hosts
^^^^^

.. tabs::

  .. group-tab:: C++

     .. doxygenfunction:: simgrid::s4u::NetZone::add_host(const std::string& name, const std::vector<double>& speed_per_pstate)
     .. doxygenfunction:: simgrid::s4u::NetZone::add_host(const std::string& name, double speed)
     .. doxygenfunction:: simgrid::s4u::NetZone::add_host(const std::string& name, const std::vector<std::string>& speed_per_pstate)
     .. doxygenfunction:: simgrid::s4u::NetZone::add_host(const std::string& name, const std::string& speed)

  .. group-tab:: Python

     .. automethod:: simgrid.NetZone.add_host

  .. group-tab:: Java

     .. javamethod:: org.simgrid.s4u.NetZone.add_host

Links
^^^^^

.. tabs::

  .. group-tab:: C++

     .. doxygenfunction:: simgrid::s4u::NetZone::add_link(const std::string &name, const std::vector< double > &bandwidths)
     .. doxygenfunction:: simgrid::s4u::NetZone::add_link(const std::string &name, double bandwidth)
     .. doxygenfunction:: simgrid::s4u::NetZone::add_link(const std::string &name, const std::vector< std::string > &bandwidths)
     .. doxygenfunction:: simgrid::s4u::NetZone::add_link(const std::string &name, const std::string &bandwidth)
     .. doxygenfunction:: simgrid::s4u::NetZone::add_split_duplex_link(const std::string &name, const std::string &bw_up, const std::string &bw_down = "")
     .. doxygenfunction:: simgrid::s4u::NetZone::add_split_duplex_link(const std::string &name, double bw_up, double bw_down = -1)

  .. group-tab:: Python

     .. automethod:: simgrid.NetZone.add_link
     .. automethod:: simgrid.NetZone.add_split_duplex_link

  .. group-tab:: Java

     .. javamethod:: org.simgrid.s4u.NetZone.add_link
     .. javamethod:: org.simgrid.s4u.NetZone.add_split_duplex_link

Router
^^^^^^

.. tabs::

  .. group-tab:: C++

     .. doxygenfunction:: simgrid::s4u::NetZone::add_router(const std::string& name)

  .. group-tab:: Python

     .. automethod:: simgrid.NetZone.add_router

.. _API_s4u_VirtualMachine:

=======================
⁣  class VirtualMachine
=======================

.. tabs::

   .. group-tab:: C++

      .. doxygenclass:: simgrid::s4u::VirtualMachine

   .. group-tab:: Java

      .. javaclass:: org.simgrid.s4u.VirtualMachine

   .. group-tab:: Python

      .. autoclass:: simgrid.VirtualMachine

Basic management
----------------
.. tabs::

   .. group-tab:: C++

      .. code-block:: C++

         #include <simgrid/s4u/VirtualMachine.hpp>

      Note that there is no VirtualMachinePtr type, and that you cannot use the RAII
      idiom on virtual machines. There is no good reason for that and could change in the future.

      .. doxygenclass:: simgrid::s4u::VirtualMachine

   .. group-tab:: Java

      .. javaclass:: org.simgrid.s4u.VirtualMachine

   .. group-tab:: Python

      .. code:: Python

         from simgrid import VirtualMachine

      A VirtualMachine is a :py:class:`~simgrid.Host`, so you can use all the members of Host on it. Within an actor
      running on a VM, :py:func:`this_actor.get_host() <simgrid.this_actor.get_host>` returns the VirtualMachine.

   .. group-tab:: C

      .. code:: C

         #include <simgrid/vm.h>

      .. doxygentypedef:: sg_vm_t
      .. cpp:type:: const s4u_VirtualMachine* const_sg_vm_t

         Pointer to a constant virtual machine object.

Creating VMs
------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Host::create_vm(const std::string &name, int core_amount)
         :noindex:
      .. doxygenfunction:: simgrid::s4u::Host::create_vm(const std::string &name, int core_amount, size_t ramsize)
         :noindex:
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::destroy

   .. group-tab:: Python

      .. automethod:: simgrid.Host.create_vm
         :noindex:
      .. automethod:: simgrid.VirtualMachine.destroy

   .. group-tab:: C

      .. doxygenfunction:: sg_vm_create_core
      .. doxygenfunction:: sg_vm_create_multicore
      .. doxygenfunction:: sg_vm_destroy

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.VirtualMachine.create_vm
      .. javamethod:: org.simgrid.s4u.VirtualMachine.destroy

Querying info
--------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::VirtualMachine::get_pm() const
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::get_ramsize() const
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::get_state() const

      .. doxygenfunction:: simgrid::s4u::VirtualMachine::set_bound(double bound)
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::set_pm(Host *pm)
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::set_ramsize(size_t ramsize)

      VirtualMachine also inherits the generic members of :ref:`class Host <API_s4u_Host>`:

   .. group-tab:: Python

      .. autoattribute:: simgrid.VirtualMachine.pm
      .. autoattribute:: simgrid.VirtualMachine.ramsize
      .. autoattribute:: simgrid.VirtualMachine.state
      .. automethod:: simgrid.VirtualMachine.set_bound

      .. autoclass:: simgrid.VirtualMachine.State
         :members:
         :undoc-members:
         :exclude-members: name, value

      VirtualMachine also inherits the generic members of :ref:`class Host <API_s4u_Host>`:

   .. group-tab:: C

      .. doxygenfunction:: sg_vm_get_ramsize(const_sg_vm_t vm)
      .. doxygenfunction:: sg_vm_set_bound(sg_vm_t vm, double bound)
      .. doxygenfunction:: sg_vm_set_ramsize(sg_vm_t vm, size_t size)

      .. doxygenfunction:: sg_vm_get_name
      .. doxygenfunction:: sg_vm_get_pm
      .. doxygenfunction:: sg_vm_is_created
      .. doxygenfunction:: sg_vm_is_running
      .. doxygenfunction:: sg_vm_is_suspended

      VirtualMachine also inherits the generic members of :ref:`class Host <API_s4u_Host>`:

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.VirtualMachine.get_pm
      .. javamethod:: org.simgrid.s4u.VirtualMachine.get_ramsize
      .. javamethod:: org.simgrid.s4u.VirtualMachine.get_state
      .. javamethod:: org.simgrid.s4u.VirtualMachine.set_bound
      .. javamethod:: org.simgrid.s4u.VirtualMachine.set_pm
      .. javamethod:: org.simgrid.s4u.VirtualMachine.set_ramsize

      VirtualMachine also inherits the generic members of :ref:`class Host <API_s4u_Host>`:

Life cycle
----------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::VirtualMachine::resume()
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::shutdown()
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::start()
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::suspend()
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::start_migration() const
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::end_migration() const

      To simulate the cost of a live migration (transferring the memory of the VM over the network), use
      ``sg_vm_migrate()`` from the live migration plugin (see :cpp:func:`sg_vm_live_migration_plugin_init`).

   .. group-tab:: Python

      .. automethod:: simgrid.VirtualMachine.start
      .. automethod:: simgrid.VirtualMachine.suspend
      .. automethod:: simgrid.VirtualMachine.resume
      .. automethod:: simgrid.VirtualMachine.shutdown

      ``migrate()`` combines the change of physical machine with the simulation of the memory transfer, as provided
      by the live migration plugin (see :py:func:`~simgrid.sg_vm_live_migration_plugin_init`).

      .. automethod:: simgrid.VirtualMachine.migrate

   .. group-tab:: C

      .. doxygenfunction:: sg_vm_start
      .. doxygenfunction:: sg_vm_suspend
      .. doxygenfunction:: sg_vm_resume
      .. doxygenfunction:: sg_vm_shutdown

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.VirtualMachine.resume
      .. javamethod:: org.simgrid.s4u.VirtualMachine.shutdown
      .. javamethod:: org.simgrid.s4u.VirtualMachine.start
      .. javamethod:: org.simgrid.s4u.VirtualMachine.suspend
      .. javamethod:: org.simgrid.s4u.VirtualMachine.start_migration
      .. javamethod:: org.simgrid.s4u.VirtualMachine.end_migration

      ``migrate()`` is a Java-specific shortcut combining :cpp:func:`set_pm() <simgrid::s4u::VirtualMachine::set_pm>`
      with ``start_migration()``/``end_migration()`` in a single call, to be used with the Live Migrationg plugin.

      .. javamethod:: org.simgrid.s4u.VirtualMachine.migrate

Signals
-------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::VirtualMachine::on_creation_cb
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::on_destruction_cb
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::on_this_destruction_cb
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::on_migration_end_cb
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::on_this_migration_end_cb
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::on_migration_start_cb
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::on_this_migration_start_cb
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::on_resume_cb
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::on_this_resume_cb
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::on_shutdown_cb
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::on_this_shutdown_cb
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::on_start_cb
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::on_this_start_cb
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::on_started_cb
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::on_this_started_cb
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::on_suspend_cb
      .. doxygenfunction:: simgrid::s4u::VirtualMachine::on_this_suspend_cb

   .. group-tab:: Python

      .. automethod:: simgrid.VirtualMachine.on_creation_cb
      .. automethod:: simgrid.VirtualMachine.on_destruction_cb
      .. automethod:: simgrid.VirtualMachine.on_this_destruction_cb
      .. automethod:: simgrid.VirtualMachine.on_migration_end_cb
      .. automethod:: simgrid.VirtualMachine.on_this_migration_end_cb
      .. automethod:: simgrid.VirtualMachine.on_migration_start_cb
      .. automethod:: simgrid.VirtualMachine.on_this_migration_start_cb
      .. automethod:: simgrid.VirtualMachine.on_resume_cb
      .. automethod:: simgrid.VirtualMachine.on_this_resume_cb
      .. automethod:: simgrid.VirtualMachine.on_shutdown_cb
      .. automethod:: simgrid.VirtualMachine.on_this_shutdown_cb
      .. automethod:: simgrid.VirtualMachine.on_start_cb
      .. automethod:: simgrid.VirtualMachine.on_this_start_cb
      .. automethod:: simgrid.VirtualMachine.on_started_cb
      .. automethod:: simgrid.VirtualMachine.on_this_started_cb
      .. automethod:: simgrid.VirtualMachine.on_suspend_cb
      .. automethod:: simgrid.VirtualMachine.on_this_suspend_cb

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.VirtualMachine.on_destruction_cb
      .. javamethod:: org.simgrid.s4u.VirtualMachine.on_this_destruction_cb
      .. javamethod:: org.simgrid.s4u.VirtualMachine.on_migration_end_cb
      .. javamethod:: org.simgrid.s4u.VirtualMachine.on_this_migration_end_cb
      .. javamethod:: org.simgrid.s4u.VirtualMachine.on_migration_start_cb
      .. javamethod:: org.simgrid.s4u.VirtualMachine.on_this_migration_start_cb
      .. javamethod:: org.simgrid.s4u.VirtualMachine.on_this_resume_cb
      .. javamethod:: org.simgrid.s4u.VirtualMachine.on_shutdown_cb
      .. javamethod:: org.simgrid.s4u.VirtualMachine.on_this_shutdown_cb
      .. javamethod:: org.simgrid.s4u.VirtualMachine.on_start_cb
      .. javamethod:: org.simgrid.s4u.VirtualMachine.on_this_start_cb
      .. javamethod:: org.simgrid.s4u.VirtualMachine.on_started_cb
      .. javamethod:: org.simgrid.s4u.VirtualMachine.on_this_started_cb
      .. javamethod:: org.simgrid.s4u.VirtualMachine.on_this_suspend_cb

.. _API_s4u_Activity:

==========
Activities
==========

==============
class Activity
==============

.. tabs::

   .. group-tab:: C++

      .. doxygenclass:: simgrid::s4u::Activity

   .. group-tab:: Java

      .. javaclass:: org.simgrid.s4u.Activity

   .. group-tab:: Python

      .. autoclass:: simgrid.Activity

      In Python, the methods common to all activities are documented in each subclass:
      :ref:`Comm <API_s4u_Comm>`, :ref:`Exec <API_s4u_Exec>` and :ref:`Io <API_s4u_Io>`.

**Known subclasses:**
:ref:`Communications <API_s4u_Comm>` (started on Mailboxes and consuming links),
:ref:`Executions <API_s4u_Exec>` (started on Host and consuming CPU resources)
:ref:`I/O <API_s4u_Io>` (started on and consuming disks).
See also the :ref:`section on activities <s4u_Activities>` above.

Basic management
----------------

.. tabs::

   .. group-tab:: C++

      .. code-block:: C++

         #include <simgrid/s4u/Activity.hpp>

      .. doxygentypedef:: ActivityPtr

   .. group-tab:: Java

      .. code-block:: Java

         import org.simgrid.s4u.Activity;

   .. group-tab:: C

      .. doxygentypedef:: sg_activity_t
      .. doxygentypedef:: const_sg_activity_t

Querying info
-------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Activity::get_cname() const
      .. doxygenfunction:: simgrid::s4u::Activity::get_name() const
      .. doxygenfunction:: simgrid::s4u::Activity::get_remaining() const
      .. doxygenfunction:: simgrid::s4u::Activity::get_state() const
      .. doxygenfunction:: simgrid::s4u::Activity::get_state_str() const
      .. doxygenfunction:: simgrid::s4u::Activity::set_remaining(double remains)
      .. doxygenfunction:: simgrid::s4u::Activity::set_state(Activity::State state)
      .. doxygenfunction:: simgrid::s4u::Activity::get_start_time() const
      .. doxygenfunction:: simgrid::s4u::Activity::get_finish_time() const
      .. doxygenfunction:: simgrid::s4u::Activity::is_canceled() const
      .. doxygenfunction:: simgrid::s4u::Activity::is_failed() const
      .. doxygenfunction:: simgrid::s4u::Activity::is_done() const
      .. doxygenfunction:: simgrid::s4u::Activity::is_assigned() const
      .. doxygenfunction:: simgrid::s4u::Activity::is_detached() const
      .. doxygenfunction:: simgrid::s4u::Activity::mark()
      .. doxygenfunction:: simgrid::s4u::Activity::is_marked() const
      .. doxygenfunction:: simgrid::s4u::Activity::get_data
      .. doxygenfunction:: simgrid::s4u::Activity::set_data

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Activity.get_name
      .. javamethod:: org.simgrid.s4u.Activity.get_remaining
      .. javamethod:: org.simgrid.s4u.Activity.get_state
      .. javamethod:: org.simgrid.s4u.Activity.get_state_str
      .. javamethod:: org.simgrid.s4u.Activity.get_start_time
      .. javamethod:: org.simgrid.s4u.Activity.get_finish_time
      .. javamethod:: org.simgrid.s4u.Activity.is_canceled
      .. javamethod:: org.simgrid.s4u.Activity.is_failed
      .. javamethod:: org.simgrid.s4u.Activity.is_done
      .. javamethod:: org.simgrid.s4u.Activity.is_assigned
      .. javamethod:: org.simgrid.s4u.Activity.is_detached
      .. javamethod:: org.simgrid.s4u.Activity.mark
      .. javamethod:: org.simgrid.s4u.Activity.is_marked
      .. javamethod:: org.simgrid.s4u.Activity.get_data
      .. javamethod:: org.simgrid.s4u.Activity.set_data

Managing Dependencies
----------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Activity::add_successor(ActivityPtr a)
      .. doxygenfunction:: simgrid::s4u::Activity::remove_successor(ActivityPtr a)
      .. doxygenfunction:: simgrid::s4u::Activity::get_successors() const
      .. doxygenfunction:: simgrid::s4u::Activity::get_dependencies() const
      .. doxygenfunction:: simgrid::s4u::Activity::dependencies_solved() const
      .. doxygenfunction:: simgrid::s4u::Activity::has_no_successor() const

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Activity.add_successor
      .. javamethod:: org.simgrid.s4u.Activity.remove_successor
      .. javamethod:: org.simgrid.s4u.Activity.get_successors
      .. javamethod:: org.simgrid.s4u.Activity.get_dependencies
      .. javamethod:: org.simgrid.s4u.Activity.dependencies_solved
      .. javamethod:: org.simgrid.s4u.Activity.has_no_successor

Activities life cycle
---------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Activity::start
      .. doxygenfunction:: simgrid::s4u::Activity::cancel
      .. doxygenfunction:: simgrid::s4u::Activity::test
      .. doxygenfunction:: simgrid::s4u::Activity::wait
      .. doxygenfunction:: simgrid::s4u::Activity::wait_for
      .. doxygenfunction:: simgrid::s4u::Activity::wait_until(double time_limit)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Activity.start
      .. javamethod:: org.simgrid.s4u.Activity.cancel
      .. javamethod:: org.simgrid.s4u.Activity.test
      .. javamethod:: org.simgrid.s4u.Activity.await_for
      .. javamethod:: org.simgrid.s4u.Activity.await_for_or_cancel
      .. javamethod:: org.simgrid.s4u.Activity.await_until

Suspending and resuming an activity
-----------------------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Activity::suspend
      .. doxygenfunction:: simgrid::s4u::Activity::resume
      .. doxygenfunction:: simgrid::s4u::Activity::is_suspended

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Activity.suspend
      .. javamethod:: org.simgrid.s4u.Activity.resume
      .. javamethod:: org.simgrid.s4u.Activity.is_suspended

.. _API_s4u_Comm:

=============
⁣  class Comm
=============

.. tabs::

   .. group-tab:: C++

      .. doxygenclass:: simgrid::s4u::Comm

   .. group-tab:: Java

      .. javaclass:: org.simgrid.s4u.Comm

   .. group-tab:: Python

      .. autoclass:: simgrid.Comm

Basic management
----------------

.. tabs::

   .. group-tab:: C++

      .. code-block:: C++

         #include <simgrid/s4u/Comm.hpp>

      .. doxygentypedef:: CommPtr

   .. group-tab:: Python

      .. code:: Python

         from simgrid import Comm

   .. group-tab:: c

      .. code:: c

         #include <simgrid/comm.h>

      .. doxygentypedef:: sg_comm_t

Querying info
-------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Comm::get_dst_data_size() const
      .. doxygenfunction:: simgrid::s4u::Comm::get_mailbox() const
      .. doxygenfunction:: simgrid::s4u::Comm::get_sender() const
      .. doxygenfunction:: simgrid::s4u::Comm::set_dst_data(void **buff)
      .. doxygenfunction:: simgrid::s4u::Comm::set_dst_data(void **buff, size_t size)
      .. doxygenfunction:: simgrid::s4u::Comm::detach()
      .. doxygenfunction:: simgrid::s4u::Comm::detach(const std::function<void(void*)>& clean_function)
      .. doxygenfunction:: simgrid::s4u::Comm::set_payload_size(uint64_t bytes)
      .. doxygenfunction:: simgrid::s4u::Comm::set_rate(double rate)
      .. doxygenfunction:: simgrid::s4u::Comm::set_src_data(void *buff)
      .. doxygenfunction:: simgrid::s4u::Comm::set_src_data(void *buff, size_t size)
      .. doxygenfunction:: simgrid::s4u::Comm::set_src_data_size(size_t size)
      .. doxygenfunction:: simgrid::s4u::Comm::get_source() const
      .. doxygenfunction:: simgrid::s4u::Comm::set_source(s4u::Host* from)
      .. doxygenfunction:: simgrid::s4u::Comm::get_destination() const
      .. doxygenfunction:: simgrid::s4u::Comm::set_destination(s4u::Host* to)
      .. doxygenfunction:: simgrid::s4u::Comm::set_mailbox(s4u::Mailbox* mailbox)
      .. doxygenfunction:: simgrid::s4u::Comm::get_name() const
      .. doxygenfunction:: simgrid::s4u::Comm::set_name(std::string_view name)
      .. doxygenfunction:: simgrid::s4u::Comm::get_tracing_category() const
      .. doxygenfunction:: simgrid::s4u::Comm::set_tracing_category(std::string_view category)
      .. doxygenfunction:: simgrid::s4u::Comm::is_assigned() const
      .. doxygenfunction:: simgrid::s4u::Comm::get_state() const
      .. doxygenfunction:: simgrid::s4u::Comm::get_state_str() const
      .. doxygenfunction:: simgrid::s4u::Comm::is_canceled() const
      .. doxygenfunction:: simgrid::s4u::Comm::is_failed() const
      .. doxygenfunction:: simgrid::s4u::Comm::is_done() const
      .. doxygenfunction:: simgrid::s4u::Comm::is_detached() const
      .. doxygenfunction:: simgrid::s4u::Comm::is_marked() const
      .. doxygenfunction:: simgrid::s4u::Comm::mark()
      .. doxygenfunction:: simgrid::s4u::Comm::get_start_time() const
      .. doxygenfunction:: simgrid::s4u::Comm::get_finish_time() const
      .. doxygenfunction:: simgrid::s4u::Comm::get_data
      .. doxygenfunction:: simgrid::s4u::Comm::set_data

   .. group-tab:: Python

      .. autoattribute:: simgrid.Comm.dst_data_size
      .. autoattribute:: simgrid.Comm.mailbox
      .. autoattribute:: simgrid.Comm.sender
      .. autoattribute:: simgrid.Comm.state_str
      .. autoattribute:: simgrid.Comm.name
      .. autoattribute:: simgrid.Comm.start_time
      .. autoattribute:: simgrid.Comm.finish_time
      .. autoattribute:: simgrid.Comm.is_assigned
      .. automethod:: simgrid.Comm.set_tracing_category
      .. autoattribute:: simgrid.Comm.remaining
      .. automethod:: simgrid.Comm.get_payload
      .. automethod:: simgrid.Comm.detach
      .. automethod:: simgrid.Comm.set_payload_size
      .. automethod:: simgrid.Comm.set_rate

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Comm.get_data
      .. javamethod:: org.simgrid.s4u.Comm.set_data
      .. javamethod:: org.simgrid.s4u.Comm.detach
      .. javamethod:: org.simgrid.s4u.Comm.get_mailbox
      .. javamethod:: org.simgrid.s4u.Comm.get_payload
      .. javamethod:: org.simgrid.s4u.Comm.get_receiver
      .. javamethod:: org.simgrid.s4u.Comm.get_remaining
      .. javamethod:: org.simgrid.s4u.Comm.get_sender
      .. javamethod:: org.simgrid.s4u.Comm.set_payload_size
      .. javamethod:: org.simgrid.s4u.Comm.set_rate
      .. javamethod:: org.simgrid.s4u.Comm.set_src_data
      .. javamethod:: org.simgrid.s4u.Comm.get_source
      .. javamethod:: org.simgrid.s4u.Comm.set_source
      .. javamethod:: org.simgrid.s4u.Comm.get_destination
      .. javamethod:: org.simgrid.s4u.Comm.set_destination
      .. javamethod:: org.simgrid.s4u.Comm.set_mailbox
      .. javamethod:: org.simgrid.s4u.Comm.get_name
      .. javamethod:: org.simgrid.s4u.Comm.set_name
      .. javamethod:: org.simgrid.s4u.Comm.get_tracing_category
      .. javamethod:: org.simgrid.s4u.Comm.set_tracing_category
      .. javamethod:: org.simgrid.s4u.Comm.is_assigned
      .. javamethod:: org.simgrid.s4u.Comm.get_state
      .. javamethod:: org.simgrid.s4u.Comm.get_state_str
      .. javamethod:: org.simgrid.s4u.Comm.is_canceled
      .. javamethod:: org.simgrid.s4u.Comm.is_failed
      .. javamethod:: org.simgrid.s4u.Comm.is_done
      .. javamethod:: org.simgrid.s4u.Comm.is_detached
      .. javamethod:: org.simgrid.s4u.Comm.is_marked
      .. javamethod:: org.simgrid.s4u.Comm.mark
      .. javamethod:: org.simgrid.s4u.Comm.get_start_time
      .. javamethod:: org.simgrid.s4u.Comm.get_finish_time

Managing Dependencies
----------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Comm::add_successor(ActivityPtr a)
      .. doxygenfunction:: simgrid::s4u::Comm::remove_successor(ActivityPtr a)
      .. doxygenfunction:: simgrid::s4u::Comm::get_successors() const
      .. doxygenfunction:: simgrid::s4u::Comm::get_dependencies() const
      .. doxygenfunction:: simgrid::s4u::Comm::dependencies_solved() const
      .. doxygenfunction:: simgrid::s4u::Comm::has_no_successor() const

   .. group-tab:: Python

      .. automethod:: simgrid.Comm.add_successor
      .. automethod:: simgrid.Comm.remove_successor
      .. autoattribute:: simgrid.Comm.dependencies_solved

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Comm.add_successor
      .. javamethod:: org.simgrid.s4u.Comm.remove_successor
      .. javamethod:: org.simgrid.s4u.Comm.get_successors
      .. javamethod:: org.simgrid.s4u.Comm.get_dependencies
      .. javamethod:: org.simgrid.s4u.Comm.dependencies_solved
      .. javamethod:: org.simgrid.s4u.Comm.has_no_successor

Direct host-to-host communication
---------------------------------

Most communications are created using :ref:`s4u_mailbox`, but you can
also start direct communications as shown below. See also the
:ref:`relevant examples <s4u_ex_comm_host2host>`.

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Comm::sendto
      .. doxygenfunction:: simgrid::s4u::Comm::sendto_init()
      .. doxygenfunction:: simgrid::s4u::Comm::sendto_init(s4u::Host *from, s4u::Host *to)
      .. doxygenfunction:: simgrid::s4u::Comm::sendto_async

   .. group-tab:: Python

      .. automethod:: simgrid.Comm.sendto
      .. automethod:: simgrid.Comm.sendto_init
      .. automethod:: simgrid.Comm.sendto_async

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Comm.sendto
      .. javamethod:: org.simgrid.s4u.Comm.sendto_init
      .. javamethod:: org.simgrid.s4u.Comm.sendto_async

Life cycle
----------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Comm::cancel
      .. doxygenfunction:: simgrid::s4u::Comm::start
      .. doxygenfunction:: simgrid::s4u::Comm::test
      .. doxygenfunction:: simgrid::s4u::Comm::wait
      .. doxygenfunction:: simgrid::s4u::Comm::wait_for
      .. doxygenfunction:: simgrid::s4u::Comm::wait_until

   .. group-tab:: Python

      .. automethod:: simgrid.Comm.cancel
      .. automethod:: simgrid.Comm.start
      .. automethod:: simgrid.Comm.test
      .. automethod:: simgrid.Comm.wait
      .. automethod:: simgrid.Comm.wait_for
      .. automethod:: simgrid.Comm.wait_until

   .. group-tab:: C

      .. doxygenfunction:: sg_comm_test
      .. doxygenfunction:: sg_comm_wait

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Comm.cancel
      .. javamethod:: org.simgrid.s4u.Comm.start
      .. javamethod:: org.simgrid.s4u.Comm.test
      .. javamethod:: org.simgrid.s4u.Comm.await
      .. javamethod:: org.simgrid.s4u.Comm.await_for
      .. javamethod:: org.simgrid.s4u.Comm.await_for_or_cancel
      .. javamethod:: org.simgrid.s4u.Comm.await_until

Suspending and resuming a communication
---------------------------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Comm::suspend
      .. doxygenfunction:: simgrid::s4u::Comm::resume
      .. doxygenfunction:: simgrid::s4u::Comm::is_suspended

   .. group-tab:: Python

      .. automethod:: simgrid.Comm.suspend
      .. automethod:: simgrid.Comm.resume
      .. autoattribute:: simgrid.Comm.is_suspended

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Comm.suspend
      .. javamethod:: org.simgrid.s4u.Comm.resume
      .. javamethod:: org.simgrid.s4u.Comm.is_suspended

Signals
-------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Comm::on_veto_cb
      .. doxygenfunction:: simgrid::s4u::Comm::on_start_cb
      .. doxygenfunction:: simgrid::s4u::Comm::on_suspend_cb
      .. doxygenfunction:: simgrid::s4u::Comm::on_resume_cb
      .. doxygenfunction:: simgrid::s4u::Comm::on_completion_cb
      .. doxygenfunction:: simgrid::s4u::Comm::on_this_veto_cb
      .. doxygenfunction:: simgrid::s4u::Comm::on_this_start_cb
      .. doxygenfunction:: simgrid::s4u::Comm::on_this_suspend_cb
      .. doxygenfunction:: simgrid::s4u::Comm::on_this_resume_cb
      .. doxygenfunction:: simgrid::s4u::Comm::on_this_completion_cb

      .. doxygenfunction:: simgrid::s4u::Comm::on_recv_cb
      .. doxygenfunction:: simgrid::s4u::Comm::on_send_cb
      .. doxygenfunction:: simgrid::s4u::Comm::on_this_recv_cb
      .. doxygenfunction:: simgrid::s4u::Comm::on_this_send_cb

   .. group-tab:: Python

      .. automethod:: simgrid.Comm.on_veto_cb
      .. automethod:: simgrid.Comm.on_start_cb
      .. automethod:: simgrid.Comm.on_suspend_cb
      .. automethod:: simgrid.Comm.on_resume_cb
      .. automethod:: simgrid.Comm.on_completion_cb
      .. automethod:: simgrid.Comm.on_this_veto_cb
      .. automethod:: simgrid.Comm.on_this_start_cb
      .. automethod:: simgrid.Comm.on_this_suspend_cb
      .. automethod:: simgrid.Comm.on_this_resume_cb
      .. automethod:: simgrid.Comm.on_this_completion_cb

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Comm.on_veto_cb
      .. javamethod:: org.simgrid.s4u.Comm.on_start_cb
      .. javamethod:: org.simgrid.s4u.Comm.on_completion_cb
      .. javamethod:: org.simgrid.s4u.Comm.on_this_veto_cb
      .. javamethod:: org.simgrid.s4u.Comm.on_this_start_cb
      .. javamethod:: org.simgrid.s4u.Comm.on_this_suspend_cb
      .. javamethod:: org.simgrid.s4u.Comm.on_this_resume_cb
      .. javamethod:: org.simgrid.s4u.Comm.on_this_completion_cb
      .. javamethod:: org.simgrid.s4u.Comm.on_recv_cb
      .. javamethod:: org.simgrid.s4u.Comm.on_send_cb
      .. javamethod:: org.simgrid.s4u.Comm.on_this_recv_cb
      .. javamethod:: org.simgrid.s4u.Comm.on_this_send_cb

.. _API_s4u_Exec:

=============
⁣  class Exec
=============

.. tabs::

   .. group-tab:: C++

      .. doxygenclass:: simgrid::s4u::Exec

   .. group-tab:: Java

      .. javaclass:: org.simgrid.s4u.Exec

   .. group-tab:: Python

      .. autoclass:: simgrid.Exec

   .. group-tab:: C

      .. doxygentypedef:: sg_exec_t
      .. doxygentypedef:: const_sg_exec_t

Basic management
----------------

.. tabs::

   .. group-tab:: C++

      .. code-block:: C++

         #include <simgrid/s4u/Exec.hpp>

      .. doxygentypedef:: ExecPtr

   .. group-tab:: Python

      .. code:: Python

         from simgrid import Exec

   .. group-tab:: C

      .. code-block:: C

         #include <simgrid/exec.h>

Querying info
-------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Exec::get_cost() const
      .. doxygenfunction:: simgrid::s4u::Exec::get_finish_time() const
      .. doxygenfunction:: simgrid::s4u::Exec::get_host() const
      .. doxygenfunction:: simgrid::s4u::Exec::get_host_number() const
      .. doxygenfunction:: simgrid::s4u::Exec::get_remaining
      .. doxygenfunction:: simgrid::s4u::Exec::get_remaining_ratio
      .. doxygenfunction:: simgrid::s4u::Exec::get_start_time() const
      .. doxygenfunction:: simgrid::s4u::Exec::set_bound(double bound)
      .. doxygenfunction:: simgrid::s4u::Exec::set_host
      .. doxygenfunction:: simgrid::s4u::Exec::set_hosts(const std::vector<s4u::Host*>& hosts)
      .. doxygenfunction:: simgrid::s4u::Exec::unset_host()
      .. doxygenfunction:: simgrid::s4u::Exec::set_priority(double priority)
      .. doxygenfunction:: simgrid::s4u::Exec::update_priority(double priority)
      .. doxygenfunction:: simgrid::s4u::Exec::set_flops_amount(double flops_amount)
      .. doxygenfunction:: simgrid::s4u::Exec::set_flops_amounts(const std::vector<double>& flops_amounts)
      .. doxygenfunction:: simgrid::s4u::Exec::set_bytes_amounts(const std::vector<double>& bytes_amounts)
      .. doxygenfunction:: simgrid::s4u::Exec::set_thread_count(int thread_count)
      .. doxygenfunction:: simgrid::s4u::Exec::get_thread_count() const
      .. doxygenfunction:: simgrid::s4u::Exec::is_parallel() const
      .. doxygenfunction:: simgrid::s4u::Exec::is_assigned() const
      .. doxygenfunction:: simgrid::s4u::Exec::get_name() const
      .. doxygenfunction:: simgrid::s4u::Exec::set_name(std::string_view name)
      .. doxygenfunction:: simgrid::s4u::Exec::get_tracing_category() const
      .. doxygenfunction:: simgrid::s4u::Exec::set_tracing_category(std::string_view category)
      .. doxygenfunction:: simgrid::s4u::Exec::get_state() const
      .. doxygenfunction:: simgrid::s4u::Exec::get_state_str() const
      .. doxygenfunction:: simgrid::s4u::Exec::is_canceled() const
      .. doxygenfunction:: simgrid::s4u::Exec::is_failed() const
      .. doxygenfunction:: simgrid::s4u::Exec::is_done() const
      .. doxygenfunction:: simgrid::s4u::Exec::is_detached() const
      .. doxygenfunction:: simgrid::s4u::Exec::is_marked() const
      .. doxygenfunction:: simgrid::s4u::Exec::mark()
      .. doxygenfunction:: simgrid::s4u::Exec::get_data
      .. doxygenfunction:: simgrid::s4u::Exec::set_data

   .. group-tab:: Python

      .. autoattribute:: simgrid.Exec.host
      .. autoattribute:: simgrid.Exec.remaining
      .. autoattribute:: simgrid.Exec.remaining_ratio
      .. autoattribute:: simgrid.Exec.state_str
      .. autoattribute:: simgrid.Exec.name
      .. autoattribute:: simgrid.Exec.start_time
      .. autoattribute:: simgrid.Exec.finish_time
      .. autoattribute:: simgrid.Exec.is_assigned
      .. automethod:: simgrid.Exec.set_tracing_category
      .. automethod:: simgrid.Exec.set_flops_amount
      .. automethod:: simgrid.Exec.set_bound

   .. group-tab:: C

      .. doxygenfunction:: sg_exec_set_bound(sg_exec_t exec, double bound)
      .. doxygenfunction:: sg_exec_get_name(const_sg_exec_t exec)
      .. doxygenfunction:: sg_exec_set_name(sg_exec_t exec, const char* name)
      .. doxygenfunction:: sg_exec_set_host(sg_exec_t exec, sg_host_t new_host)
      .. doxygenfunction:: sg_exec_get_remaining(const_sg_exec_t exec)
      .. doxygenfunction:: sg_exec_get_remaining_ratio(const_sg_exec_t exec)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Exec.get_cost
      .. javamethod:: org.simgrid.s4u.Exec.get_finish_time
      .. javamethod:: org.simgrid.s4u.Exec.get_host
      .. javamethod:: org.simgrid.s4u.Exec.get_host_number
      .. javamethod:: org.simgrid.s4u.Exec.get_remaining
      .. javamethod:: org.simgrid.s4u.Exec.get_remaining_ratio
      .. javamethod:: org.simgrid.s4u.Exec.get_start_time
      .. javamethod:: org.simgrid.s4u.Exec.set_bound
      .. javamethod:: org.simgrid.s4u.Exec.set_host
      .. javamethod:: org.simgrid.s4u.Exec.set_hosts
      .. javamethod:: org.simgrid.s4u.Exec.unset_host
      .. javamethod:: org.simgrid.s4u.Exec.unset_hosts
      .. javamethod:: org.simgrid.s4u.Exec.set_priority
      .. javamethod:: org.simgrid.s4u.Exec.update_priority
      .. javamethod:: org.simgrid.s4u.Exec.set_flops_amount
      .. javamethod:: org.simgrid.s4u.Exec.set_flops_amounts
      .. javamethod:: org.simgrid.s4u.Exec.set_bytes_amounts
      .. javamethod:: org.simgrid.s4u.Exec.set_thread_count
      .. javamethod:: org.simgrid.s4u.Exec.get_thread_count
      .. javamethod:: org.simgrid.s4u.Exec.is_parallel
      .. javamethod:: org.simgrid.s4u.Exec.is_assigned
      .. javamethod:: org.simgrid.s4u.Exec.get_name
      .. javamethod:: org.simgrid.s4u.Exec.set_name
      .. javamethod:: org.simgrid.s4u.Exec.get_tracing_category
      .. javamethod:: org.simgrid.s4u.Exec.set_tracing_category
      .. javamethod:: org.simgrid.s4u.Exec.get_state
      .. javamethod:: org.simgrid.s4u.Exec.get_state_str
      .. javamethod:: org.simgrid.s4u.Exec.is_canceled
      .. javamethod:: org.simgrid.s4u.Exec.is_failed
      .. javamethod:: org.simgrid.s4u.Exec.is_done
      .. javamethod:: org.simgrid.s4u.Exec.is_detached
      .. javamethod:: org.simgrid.s4u.Exec.is_marked
      .. javamethod:: org.simgrid.s4u.Exec.mark
      .. javamethod:: org.simgrid.s4u.Exec.get_data
      .. javamethod:: org.simgrid.s4u.Exec.set_data

Managing Dependencies
----------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Exec::add_successor(ActivityPtr a)
      .. doxygenfunction:: simgrid::s4u::Exec::remove_successor(ActivityPtr a)
      .. doxygenfunction:: simgrid::s4u::Exec::get_successors() const
      .. doxygenfunction:: simgrid::s4u::Exec::get_dependencies() const
      .. doxygenfunction:: simgrid::s4u::Exec::dependencies_solved() const
      .. doxygenfunction:: simgrid::s4u::Exec::has_no_successor() const

   .. group-tab:: Python

      .. automethod:: simgrid.Exec.add_successor
      .. automethod:: simgrid.Exec.remove_successor
      .. autoattribute:: simgrid.Exec.dependencies_solved

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Exec.add_successor
      .. javamethod:: org.simgrid.s4u.Exec.remove_successor
      .. javamethod:: org.simgrid.s4u.Exec.get_successors
      .. javamethod:: org.simgrid.s4u.Exec.get_dependencies
      .. javamethod:: org.simgrid.s4u.Exec.dependencies_solved
      .. javamethod:: org.simgrid.s4u.Exec.has_no_successor

Life cycle
----------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Exec::cancel
      .. doxygenfunction:: simgrid::s4u::Exec::start
      .. doxygenfunction:: simgrid::s4u::Exec::test
      .. doxygenfunction:: simgrid::s4u::Exec::wait
      .. doxygenfunction:: simgrid::s4u::Exec::init()
      .. doxygenfunction:: simgrid::s4u::Exec::detach()

   .. group-tab:: Python

       .. automethod:: simgrid.Exec.cancel
       .. automethod:: simgrid.Exec.start
       .. automethod:: simgrid.Exec.test
       .. automethod:: simgrid.Exec.wait
      .. automethod:: simgrid.Exec.wait_for
      .. automethod:: simgrid.Exec.wait_until
      .. automethod:: simgrid.Exec.init
      .. automethod:: simgrid.Exec.detach

   .. group-tab:: C

       .. doxygenfunction:: sg_exec_start(sg_exec_t exec)
       .. doxygenfunction:: sg_exec_cancel(sg_exec_t exec);
       .. doxygenfunction:: sg_exec_test(sg_exec_t exec);
       .. doxygenfunction:: sg_exec_wait(sg_exec_t exec);

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Exec.cancel
      .. javamethod:: org.simgrid.s4u.Exec.start
      .. javamethod:: org.simgrid.s4u.Exec.test
      .. javamethod:: org.simgrid.s4u.Exec.await
      .. javamethod:: org.simgrid.s4u.Exec.await_for
      .. javamethod:: org.simgrid.s4u.Exec.await_for_or_cancel
      .. javamethod:: org.simgrid.s4u.Exec.await_until
      .. javamethod:: org.simgrid.s4u.Exec.init
      .. javamethod:: org.simgrid.s4u.Exec.detach

Suspending and resuming an execution
------------------------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Exec::suspend
      .. doxygenfunction:: simgrid::s4u::Exec::resume
      .. doxygenfunction:: simgrid::s4u::Exec::is_suspended

   .. group-tab:: Python

      .. automethod:: simgrid.Exec.suspend
      .. automethod:: simgrid.Exec.resume
      .. autoattribute:: simgrid.Exec.is_suspended

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Exec.suspend
      .. javamethod:: org.simgrid.s4u.Exec.resume
      .. javamethod:: org.simgrid.s4u.Exec.is_suspended

Signals
-------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Exec::on_veto_cb
      .. doxygenfunction:: simgrid::s4u::Exec::on_start_cb
      .. doxygenfunction:: simgrid::s4u::Exec::on_suspend_cb
      .. doxygenfunction:: simgrid::s4u::Exec::on_resume_cb
      .. doxygenfunction:: simgrid::s4u::Exec::on_completion_cb
      .. doxygenfunction:: simgrid::s4u::Exec::on_this_veto_cb
      .. doxygenfunction:: simgrid::s4u::Exec::on_this_start_cb
      .. doxygenfunction:: simgrid::s4u::Exec::on_this_suspend_cb
      .. doxygenfunction:: simgrid::s4u::Exec::on_this_resume_cb
      .. doxygenfunction:: simgrid::s4u::Exec::on_this_completion_cb

   .. group-tab:: Python

      .. automethod:: simgrid.Exec.on_veto_cb
      .. automethod:: simgrid.Exec.on_start_cb
      .. automethod:: simgrid.Exec.on_suspend_cb
      .. automethod:: simgrid.Exec.on_resume_cb
      .. automethod:: simgrid.Exec.on_completion_cb
      .. automethod:: simgrid.Exec.on_this_veto_cb
      .. automethod:: simgrid.Exec.on_this_start_cb
      .. automethod:: simgrid.Exec.on_this_suspend_cb
      .. automethod:: simgrid.Exec.on_this_resume_cb
      .. automethod:: simgrid.Exec.on_this_completion_cb

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Exec.on_veto_cb
      .. javamethod:: org.simgrid.s4u.Exec.on_start_cb
      .. javamethod:: org.simgrid.s4u.Exec.on_completion_cb
      .. javamethod:: org.simgrid.s4u.Exec.on_this_veto_cb
      .. javamethod:: org.simgrid.s4u.Exec.on_this_start_cb
      .. javamethod:: org.simgrid.s4u.Exec.on_this_suspend_cb
      .. javamethod:: org.simgrid.s4u.Exec.on_this_resume_cb
      .. javamethod:: org.simgrid.s4u.Exec.on_this_completion_cb

.. _API_s4u_Io:

===========
⁣  class Io
===========

.. tabs::

   .. group-tab:: C++

      .. doxygenclass:: simgrid::s4u::Io

   .. group-tab:: Java

      .. javaclass:: org.simgrid.s4u.Io

   .. group-tab:: Python

      .. autoclass:: simgrid.Io

Basic management
----------------

.. tabs::

   .. group-tab:: C++

      .. code-block:: C++

         #include <simgrid/s4u/Io.hpp>

      .. doxygentypedef:: IoPtr

   .. group-tab:: Python

      .. code:: Python

         from simgrid import Io

      .. autoclass:: simgrid.IoOpType

Querying info
-------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Io::get_performed_ioops() const
      .. doxygenfunction:: simgrid::s4u::Io::get_remaining
      .. doxygenfunction:: simgrid::s4u::Io::set_disk(const s4u::Disk* disk)
      .. doxygenfunction:: simgrid::s4u::Io::set_priority(double priority)
      .. doxygenfunction:: simgrid::s4u::Io::update_priority(double priority)
      .. doxygenfunction:: simgrid::s4u::Io::set_size(sg_size_t size)
      .. doxygenfunction:: simgrid::s4u::Io::set_op_type(OpType type)
      .. doxygenfunction:: simgrid::s4u::Io::set_source(s4u::Host* from, const Disk* from_disk)
      .. doxygenfunction:: simgrid::s4u::Io::set_destination(s4u::Host* to, const Disk* to_disk)
      .. doxygenfunction:: simgrid::s4u::Io::is_assigned() const
      .. doxygenfunction:: simgrid::s4u::Io::get_name() const
      .. doxygenfunction:: simgrid::s4u::Io::set_name(std::string_view name)
      .. doxygenfunction:: simgrid::s4u::Io::get_tracing_category() const
      .. doxygenfunction:: simgrid::s4u::Io::set_tracing_category(std::string_view category)
      .. doxygenfunction:: simgrid::s4u::Io::get_state() const
      .. doxygenfunction:: simgrid::s4u::Io::get_state_str() const
      .. doxygenfunction:: simgrid::s4u::Io::is_canceled() const
      .. doxygenfunction:: simgrid::s4u::Io::is_failed() const
      .. doxygenfunction:: simgrid::s4u::Io::is_done() const
      .. doxygenfunction:: simgrid::s4u::Io::is_detached() const
      .. doxygenfunction:: simgrid::s4u::Io::is_marked() const
      .. doxygenfunction:: simgrid::s4u::Io::mark()
      .. doxygenfunction:: simgrid::s4u::Io::get_start_time() const
      .. doxygenfunction:: simgrid::s4u::Io::get_finish_time() const
      .. doxygenfunction:: simgrid::s4u::Io::get_data
      .. doxygenfunction:: simgrid::s4u::Io::set_data

   .. group-tab:: Python

      .. autoattribute:: simgrid.Io.remaining
      .. autoattribute:: simgrid.Io.state_str
      .. autoattribute:: simgrid.Io.name
      .. autoattribute:: simgrid.Io.start_time
      .. autoattribute:: simgrid.Io.finish_time
      .. autoattribute:: simgrid.Io.is_assigned
      .. automethod:: simgrid.Io.set_tracing_category
      .. automethod:: simgrid.Io.update_priority

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Io.get_performed_ioops
      .. javamethod:: org.simgrid.s4u.Io.get_remaining
      .. javamethod:: org.simgrid.s4u.Io.set_disk
      .. javamethod:: org.simgrid.s4u.Io.set_priority
      .. javamethod:: org.simgrid.s4u.Io.update_priority
      .. javamethod:: org.simgrid.s4u.Io.set_size
      .. javamethod:: org.simgrid.s4u.Io.set_op_type
      .. javamethod:: org.simgrid.s4u.Io.set_source
      .. javamethod:: org.simgrid.s4u.Io.set_destination
      .. javamethod:: org.simgrid.s4u.Io.is_assigned
      .. javamethod:: org.simgrid.s4u.Io.get_name
      .. javamethod:: org.simgrid.s4u.Io.set_name
      .. javamethod:: org.simgrid.s4u.Io.get_tracing_category
      .. javamethod:: org.simgrid.s4u.Io.set_tracing_category
      .. javamethod:: org.simgrid.s4u.Io.get_state
      .. javamethod:: org.simgrid.s4u.Io.get_state_str
      .. javamethod:: org.simgrid.s4u.Io.is_canceled
      .. javamethod:: org.simgrid.s4u.Io.is_failed
      .. javamethod:: org.simgrid.s4u.Io.is_done
      .. javamethod:: org.simgrid.s4u.Io.is_detached
      .. javamethod:: org.simgrid.s4u.Io.is_marked
      .. javamethod:: org.simgrid.s4u.Io.mark
      .. javamethod:: org.simgrid.s4u.Io.get_start_time
      .. javamethod:: org.simgrid.s4u.Io.get_finish_time
      .. javamethod:: org.simgrid.s4u.Io.get_data
      .. javamethod:: org.simgrid.s4u.Io.set_data

Managing Dependencies
----------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Io::add_successor(ActivityPtr a)
      .. doxygenfunction:: simgrid::s4u::Io::remove_successor(ActivityPtr a)
      .. doxygenfunction:: simgrid::s4u::Io::get_successors() const
      .. doxygenfunction:: simgrid::s4u::Io::get_dependencies() const
      .. doxygenfunction:: simgrid::s4u::Io::dependencies_solved() const
      .. doxygenfunction:: simgrid::s4u::Io::has_no_successor() const

   .. group-tab:: Python

      .. automethod:: simgrid.Io.add_successor
      .. automethod:: simgrid.Io.remove_successor
      .. autoattribute:: simgrid.Io.dependencies_solved

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Io.add_successor
      .. javamethod:: org.simgrid.s4u.Io.remove_successor
      .. javamethod:: org.simgrid.s4u.Io.get_successors
      .. javamethod:: org.simgrid.s4u.Io.get_dependencies
      .. javamethod:: org.simgrid.s4u.Io.dependencies_solved
      .. javamethod:: org.simgrid.s4u.Io.has_no_successor

Life cycle
----------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Io::cancel
      .. doxygenfunction:: simgrid::s4u::Io::start
      .. doxygenfunction:: simgrid::s4u::Io::test
      .. doxygenfunction:: simgrid::s4u::Io::wait
      .. doxygenfunction:: simgrid::s4u::Io::init()
      .. doxygenfunction:: simgrid::s4u::Io::detach()
      .. doxygenfunction:: simgrid::s4u::Io::streamto
      .. doxygenfunction:: simgrid::s4u::Io::streamto_init
      .. doxygenfunction:: simgrid::s4u::Io::streamto_async

   .. group-tab:: Python

      .. automethod:: simgrid.Io.cancel
      .. automethod:: simgrid.Io.start
      .. automethod:: simgrid.Io.test
      .. automethod:: simgrid.Io.wait
      .. automethod:: simgrid.Io.wait_for
      .. automethod:: simgrid.Io.wait_until
      .. automethod:: simgrid.Io.detach

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Io.cancel
      .. javamethod:: org.simgrid.s4u.Io.start
      .. javamethod:: org.simgrid.s4u.Io.test
      .. javamethod:: org.simgrid.s4u.Io.await
      .. javamethod:: org.simgrid.s4u.Io.await_for
      .. javamethod:: org.simgrid.s4u.Io.await_for_or_cancel
      .. javamethod:: org.simgrid.s4u.Io.await_until
      .. javamethod:: org.simgrid.s4u.Io.init
      .. javamethod:: org.simgrid.s4u.Io.detach
      .. javamethod:: org.simgrid.s4u.Io.streamto
      .. javamethod:: org.simgrid.s4u.Io.streamto_init
      .. javamethod:: org.simgrid.s4u.Io.streamto_async

Suspending and resuming an I/O
-------------------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Io::suspend
      .. doxygenfunction:: simgrid::s4u::Io::resume
      .. doxygenfunction:: simgrid::s4u::Io::is_suspended

   .. group-tab:: Python

      .. automethod:: simgrid.Io.suspend
      .. automethod:: simgrid.Io.resume
      .. autoattribute:: simgrid.Io.is_suspended

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Io.suspend
      .. javamethod:: org.simgrid.s4u.Io.resume
      .. javamethod:: org.simgrid.s4u.Io.is_suspended


Signals
-------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Io::on_veto_cb
      .. doxygenfunction:: simgrid::s4u::Io::on_start_cb
      .. doxygenfunction:: simgrid::s4u::Io::on_suspend_cb
      .. doxygenfunction:: simgrid::s4u::Io::on_resume_cb
      .. doxygenfunction:: simgrid::s4u::Io::on_completion_cb
      .. doxygenfunction:: simgrid::s4u::Io::on_this_veto_cb
      .. doxygenfunction:: simgrid::s4u::Io::on_this_start_cb
      .. doxygenfunction:: simgrid::s4u::Io::on_this_suspend_cb
      .. doxygenfunction:: simgrid::s4u::Io::on_this_resume_cb
      .. doxygenfunction:: simgrid::s4u::Io::on_this_completion_cb

   .. group-tab:: Python

      .. automethod:: simgrid.Io.on_veto_cb
      .. automethod:: simgrid.Io.on_start_cb
      .. automethod:: simgrid.Io.on_suspend_cb
      .. automethod:: simgrid.Io.on_resume_cb
      .. automethod:: simgrid.Io.on_completion_cb
      .. automethod:: simgrid.Io.on_this_veto_cb
      .. automethod:: simgrid.Io.on_this_start_cb
      .. automethod:: simgrid.Io.on_this_suspend_cb
      .. automethod:: simgrid.Io.on_this_resume_cb
      .. automethod:: simgrid.Io.on_this_completion_cb

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Io.on_veto_cb
      .. javamethod:: org.simgrid.s4u.Io.on_start_cb
      .. javamethod:: org.simgrid.s4u.Io.on_completion_cb
      .. javamethod:: org.simgrid.s4u.Io.on_this_veto_cb
      .. javamethod:: org.simgrid.s4u.Io.on_this_start_cb
      .. javamethod:: org.simgrid.s4u.Io.on_this_suspend_cb
      .. javamethod:: org.simgrid.s4u.Io.on_this_resume_cb
      .. javamethod:: org.simgrid.s4u.Io.on_this_completion_cb

.. _API_s4u_Mess:

=============
⁣  class Mess
=============

.. tabs::

   .. group-tab:: C++

      .. doxygenclass:: simgrid::s4u::Mess

   .. group-tab:: Java

      .. javaclass:: org.simgrid.s4u.Mess

   .. group-tab:: Python

      .. autoclass:: simgrid.Mess

Basic management
----------------

.. tabs::

   .. group-tab:: C++

      .. code-block:: C++

         #include <simgrid/s4u/Mess.hpp>

      .. doxygentypedef:: MessPtr

   .. group-tab:: Python

      .. code:: Python

         from simgrid import Mess

Querying info
-------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Mess::get_queue
      .. doxygenfunction:: simgrid::s4u::Mess::set_queue
      .. doxygenfunction:: simgrid::s4u::Mess::get_payload
      .. doxygenfunction:: simgrid::s4u::Mess::set_payload
      .. doxygenfunction:: simgrid::s4u::Mess::set_dst_data
      .. doxygenfunction:: simgrid::s4u::Mess::get_sender
      .. doxygenfunction:: simgrid::s4u::Mess::get_receiver

   .. group-tab:: Python

      .. autoattribute:: simgrid.Mess.queue
      .. automethod:: simgrid.Mess.get_payload
      .. autoattribute:: simgrid.Mess.sender
      .. autoattribute:: simgrid.Mess.receiver
      .. autoattribute:: simgrid.Mess.name
      .. autoattribute:: simgrid.Mess.state_str
      .. autoattribute:: simgrid.Mess.start_time
      .. autoattribute:: simgrid.Mess.finish_time
      .. autoattribute:: simgrid.Mess.is_assigned
      .. automethod:: simgrid.Mess.set_tracing_category

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Mess.get_queue
      .. javamethod:: org.simgrid.s4u.Mess.set_queue
      .. javamethod:: org.simgrid.s4u.Mess.get_payload
      .. javamethod:: org.simgrid.s4u.Mess.set_payload
      .. javamethod:: org.simgrid.s4u.Mess.get_sender
      .. javamethod:: org.simgrid.s4u.Mess.get_receiver

Managing Dependencies
---------------------

.. tabs::

   .. group-tab:: Python

      .. autoattribute:: simgrid.Mess.dependencies_solved
      .. automethod:: simgrid.Mess.add_successor
      .. automethod:: simgrid.Mess.remove_successor

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Mess.add_successor
      .. javamethod:: org.simgrid.s4u.Mess.remove_successor

Life cycle
----------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Mess::wait_for

   .. group-tab:: Python

      .. automethod:: simgrid.Mess.cancel
      .. automethod:: simgrid.Mess.start
      .. automethod:: simgrid.Mess.test
      .. automethod:: simgrid.Mess.wait
      .. automethod:: simgrid.Mess.wait_for
      .. automethod:: simgrid.Mess.wait_until
      .. automethod:: simgrid.Mess.detach

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Mess.cancel
      .. javamethod:: org.simgrid.s4u.Mess.await
      .. javamethod:: org.simgrid.s4u.Mess.await_for

Suspending and resuming a message
---------------------------------

.. tabs::

   .. group-tab:: Python

      .. automethod:: simgrid.Mess.suspend
      .. automethod:: simgrid.Mess.resume
      .. autoattribute:: simgrid.Mess.is_suspended

Signals
-------

.. tabs::

   .. group-tab:: Python

      .. automethod:: simgrid.Mess.on_veto_cb
      .. automethod:: simgrid.Mess.on_start_cb
      .. automethod:: simgrid.Mess.on_suspend_cb
      .. automethod:: simgrid.Mess.on_resume_cb
      .. automethod:: simgrid.Mess.on_completion_cb
      .. automethod:: simgrid.Mess.on_this_veto_cb
      .. automethod:: simgrid.Mess.on_this_start_cb
      .. automethod:: simgrid.Mess.on_this_suspend_cb
      .. automethod:: simgrid.Mess.on_this_resume_cb
      .. automethod:: simgrid.Mess.on_this_completion_cb

.. _API_s4u_ActivitySet:

====================
⁣  class ActivitySet
====================

.. tabs::

   .. group-tab:: C++

      .. doxygenclass:: simgrid::s4u::ActivitySet

   .. group-tab:: Java

      .. javaclass:: org.simgrid.s4u.ActivitySet

   .. group-tab:: Python

      .. autoclass:: simgrid.ActivitySet

   .. group-tab:: C

      .. doxygentypedef:: sg_activity_set_t
      .. doxygentypedef:: const_sg_activity_set_t

Basic management
----------------

.. tabs::

   .. group-tab:: C++

      .. code-block:: C++

         #include <simgrid/s4u/ActivitySet.hpp>

      .. doxygentypedef:: ActivitySetPtr

   .. group-tab:: Python

      .. code:: Python

         from simgrid import ActivitySet

   .. group-tab:: C

      .. code-block:: C

         #include <simgrid/activity_set.h>

      .. doxygenfunction:: sg_activity_set_init
      .. doxygenfunction:: sg_activity_set_delete

Managing activities
-------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::ActivitySet::push
      .. doxygenfunction:: simgrid::s4u::ActivitySet::erase
      .. doxygenfunction:: simgrid::s4u::ActivitySet::empty
      .. doxygenfunction:: simgrid::s4u::ActivitySet::size
      .. doxygenfunction:: simgrid::s4u::ActivitySet::at(unsigned int index)
      .. doxygenfunction:: simgrid::s4u::ActivitySet::clear()

   .. group-tab:: Python

      .. automethod:: simgrid.ActivitySet.push
      .. automethod:: simgrid.ActivitySet.erase
      .. automethod:: simgrid.ActivitySet.empty
      .. autoattribute:: simgrid.ActivitySet.size

   .. group-tab:: c

      .. doxygenfunction:: sg_activity_set_push
      .. doxygenfunction:: sg_activity_set_erase
      .. doxygenfunction:: sg_activity_set_empty
      .. doxygenfunction:: sg_activity_set_size

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.ActivitySet.push
      .. javamethod:: org.simgrid.s4u.ActivitySet.erase
      .. javamethod:: org.simgrid.s4u.ActivitySet.empty
      .. javamethod:: org.simgrid.s4u.ActivitySet.size
      .. javamethod:: org.simgrid.s4u.ActivitySet.at
      .. javamethod:: org.simgrid.s4u.ActivitySet.clear

Interacting with the set
------------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::ActivitySet::test_any
      .. doxygenfunction:: simgrid::s4u::ActivitySet::wait_all
      .. doxygenfunction:: simgrid::s4u::ActivitySet::wait_all_for
      .. doxygenfunction:: simgrid::s4u::ActivitySet::wait_any
      .. doxygenfunction:: simgrid::s4u::ActivitySet::wait_any_for

   .. group-tab:: Python

      .. automethod:: simgrid.ActivitySet.test_any
      .. automethod:: simgrid.ActivitySet.wait_all
      .. automethod:: simgrid.ActivitySet.wait_all_for
      .. automethod:: simgrid.ActivitySet.wait_any
      .. automethod:: simgrid.ActivitySet.wait_any_for

   .. group-tab:: c

      .. doxygenfunction:: sg_activity_set_test_any
      .. doxygenfunction:: sg_activity_set_wait_all
      .. doxygenfunction:: sg_activity_set_wait_all_for
      .. doxygenfunction:: sg_activity_set_wait_any
      .. doxygenfunction:: sg_activity_set_wait_any_for
      .. doxygenfunction:: sg_activity_unref

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.ActivitySet.test_any
      .. javamethod:: org.simgrid.s4u.ActivitySet.await_all
      .. javamethod:: org.simgrid.s4u.ActivitySet.await_all_for
      .. javamethod:: org.simgrid.s4u.ActivitySet.await_any
      .. javamethod:: org.simgrid.s4u.ActivitySet.await_any_for

Dealing with failed activities
------------------------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::ActivitySet::get_failed_activity()
      .. doxygenfunction:: simgrid::s4u::ActivitySet::has_failed_activities() const

   .. group-tab:: Python

      .. automethod:: simgrid.ActivitySet.get_failed_activity
      .. automethod:: simgrid.ActivitySet.has_failed_activities

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.ActivitySet.get_failed_activity
      .. javamethod:: org.simgrid.s4u.ActivitySet.has_failed_activities

.. _API_s4u_Tasks:

==========
Tasks
==========

==============
class Task
==============

.. tabs::

   .. group-tab:: C++

      .. doxygenclass:: simgrid::s4u::Task

   .. group-tab:: Java

      .. javaclass:: org.simgrid.s4u.Task

**Known subclasses:**
:ref:`Communication Tasks <API_s4u_CommTask>`,
:ref:`Executions Tasks <API_s4u_ExecTask>`,
:ref:`I/O Tasks <API_s4u_IoTask>`.
See also the :ref:`section on activities <s4u_Tasks>` above.

Basic management
----------------

.. tabs::

   .. group-tab:: C++

      .. code-block:: C++

         #include <simgrid/s4u/Task.hpp>

      .. doxygentypedef:: TaskPtr

   .. group-tab:: Java

      .. code-block:: Java

         import org.simgrid.s4u.Task;

Querying info
-------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::Task::get_cname() const
      .. doxygenfunction:: simgrid::s4u::Task::get_name() const
      .. doxygenfunction:: simgrid::s4u::Task::get_count(const std::string& instance) const
      .. doxygenfunction:: simgrid::s4u::Task::get_amount(const std::string& instance) const
      .. doxygenfunction:: simgrid::s4u::Task::get_queued_firings(const std::string& instance) const
      .. doxygenfunction:: simgrid::s4u::Task::get_running_count(const std::string& instance) const
      .. doxygenfunction:: simgrid::s4u::Task::get_parallelism_degree(const std::string& instance) const
      .. doxygenfunction:: simgrid::s4u::Task::set_name(std::string name)

Life cycle
----------

.. tabs::

   .. group-tab:: C++
      .. doxygenfunction:: simgrid::s4u::Task::enqueue_firings(int n)
      .. doxygenfunction:: simgrid::s4u::Task::set_amount(double amount, std::string instance)
      .. doxygenfunction:: simgrid::s4u::Task::set_parallelism_degree(int n, const std::string & instance = "all")

Managing Dependencies
---------------------

.. tabs::

   .. group-tab:: C++
      .. doxygenfunction:: simgrid::s4u::Task::add_successor(TaskPtr t)
      .. doxygenfunction:: simgrid::s4u::Task::remove_successor(TaskPtr t)
      .. doxygenfunction:: simgrid::s4u::Task::remove_all_successors()
      .. doxygenfunction:: simgrid::s4u::Task::get_successors() const

Managing Tokens
---------------

.. doxygenclass:: simgrid::s4u::Token

.. tabs::

   .. group-tab:: C++
      .. doxygenfunction:: simgrid::s4u::Task::get_token_from(TaskPtr t) const
      .. doxygenfunction:: simgrid::s4u::Task::get_tokens_from(TaskPtr t) const
      .. doxygenfunction:: simgrid::s4u::Task::deque_token_from(TaskPtr t)
      .. doxygenfunction:: simgrid::s4u::Task::set_token(std::shared_ptr<Token> token)

Signals
-------

.. tabs::

   .. group-tab:: C++
      .. doxygenfunction:: simgrid::s4u::Task::on_start_cb
      .. doxygenfunction:: simgrid::s4u::Task::on_this_start_cb
      .. doxygenfunction:: simgrid::s4u::Task::on_completion_cb
      .. doxygenfunction:: simgrid::s4u::Task::on_this_completion_cb

.. _API_s4u_CommTask:

=================
⁣  class CommTask
=================
.. tabs::

   .. group-tab:: C++

      .. doxygenclass:: simgrid::s4u::CommTask

   .. group-tab:: Java

      .. javaclass:: org.simgrid.s4u.CommTask

Basic management
----------------

.. tabs::

   .. group-tab:: C++

      .. code-block:: C++

         #include <simgrid/s4u/Task.hpp>

      .. doxygentypedef:: CommTaskPtr

   .. group-tab:: Java

      .. code-block:: Java

         import org.simgrid.s4u.CommTask;

Querying info
-------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::CommTask::get_source() const
      .. doxygenfunction:: simgrid::s4u::CommTask::get_destination() const
      .. doxygenfunction:: simgrid::s4u::CommTask::get_bytes() const
      .. doxygenfunction:: simgrid::s4u::CommTask::set_source(Host* source);
      .. doxygenfunction:: simgrid::s4u::CommTask::set_destination(Host* destination);
      .. doxygenfunction:: simgrid::s4u::CommTask::set_bytes(double bytes)


.. _API_s4u_ExecTask:

=================
⁣  class ExecTask
=================
.. tabs::

   .. group-tab:: C++

      .. doxygenclass:: simgrid::s4u::ExecTask

   .. group-tab:: Java

      .. javaclass:: org.simgrid.s4u.ExecTask

Basic management
----------------

.. tabs::

   .. group-tab:: C++

      .. code-block:: C++

         #include <simgrid/s4u/Task.hpp>

      .. doxygentypedef:: ExecTaskPtr

   .. group-tab:: Java

      .. code-block:: Java

         import org.simgrid.s4u.ExecTask;

Querying info
-------------

.. tabs::

   .. group-tab:: C++

      .. doxygenfunction:: simgrid::s4u::ExecTask::get_host(std::string instance) const
      .. doxygenfunction:: simgrid::s4u::ExecTask::get_flops(std::string instance) const
      .. doxygenfunction:: simgrid::s4u::ExecTask::set_host(Host* host, std::string instance);
      .. doxygenfunction:: simgrid::s4u::ExecTask::set_flops(double flops, std::string instance);
      .. doxygenfunction:: simgrid::s4u::ExecTask::add_instances(int n);
      .. doxygenfunction:: simgrid::s4u::ExecTask::remove_instances(int n);

.. _API_s4u_IoTask:

================
⁣  class IoTask
================
.. tabs::

   .. group-tab:: C++

      .. doxygenclass:: simgrid::s4u::IoTask

   .. group-tab:: Java

      .. javaclass:: org.simgrid.s4u.IoTask

Basic management
----------------

.. tabs::

   .. group-tab:: C++

      .. code-block:: C++

         #include <simgrid/s4u/Task.hpp>

      .. doxygentypedef:: IoTaskPtr

Querying info
-------------

.. tabs::

   .. group-tab:: C++

     .. doxygenfunction:: simgrid::s4u::IoTask::get_disk() const
     .. doxygenfunction:: simgrid::s4u::IoTask::get_bytes() const
     .. doxygenfunction:: simgrid::s4u::IoTask::get_op_type() const
     .. doxygenfunction:: simgrid::s4u::IoTask::set_disk(Disk* disk);
     .. doxygenfunction:: simgrid::s4u::IoTask::set_bytes(double bytes);
     .. doxygenfunction:: simgrid::s4u::IoTask::set_op_type(Io::OpType type);

.. _API_s4u_Synchronizations:

=======================
Synchronization Objects
=======================

.. _API_s4u_Mutex:

==============
⁣  Mutex
==============

.. tabs::

   .. group-tab:: C++

      .. doxygenclass:: simgrid::s4u::Mutex

   .. group-tab:: Java

      .. javaclass:: org.simgrid.s4u.Mutex

   .. group-tab:: Python

      .. autoclass:: simgrid.Mutex

Basic management
----------------

   .. tabs::

      .. group-tab:: C++

         .. code-block:: C++

            #include <simgrid/s4u/Mutex.hpp>

         .. doxygentypedef:: MutexPtr

         .. doxygenfunction:: simgrid::s4u::Mutex::create

      .. group-tab:: Python

         .. code-block:: Python

            from simgrid import Mutex
            mutex = Mutex()

            # Use a context manager to acquire and automatically release the mutex
            # when leaving the scope.
            with mutex:
                # Access shared resource ...
                pass

         .. automethod:: simgrid.Mutex.__init__

      .. group-tab:: C

         .. code-block:: C

            #include <simgrid/mutex.h>

         .. doxygentypedef:: sg_mutex_t
         .. cpp:type:: const s4u_Mutex* const_sg_mutex_t

            Pointer to a constant mutex object.

         .. doxygenfunction:: sg_mutex_init()
         .. doxygenfunction:: sg_mutex_destroy(const_sg_mutex_t mutex)

      .. group-tab:: Java

         .. javamethod:: org.simgrid.s4u.Mutex.create

Locking
-------

   .. tabs::

      .. group-tab:: C++

         .. doxygenfunction:: simgrid::s4u::Mutex::lock()
         .. doxygenfunction:: simgrid::s4u::Mutex::try_lock()
         .. doxygenfunction:: simgrid::s4u::Mutex::unlock()
         .. doxygenfunction:: simgrid::s4u::Mutex::get_owner()

      .. group-tab:: Python

         .. automethod:: simgrid.Mutex.lock
         .. automethod:: simgrid.Mutex.try_lock
         .. automethod:: simgrid.Mutex.unlock

      .. group-tab:: C

         .. doxygenfunction:: sg_mutex_lock(sg_mutex_t mutex)
         .. doxygenfunction:: sg_mutex_try_lock(sg_mutex_t mutex)
         .. doxygenfunction:: sg_mutex_unlock(sg_mutex_t mutex)

      .. group-tab:: Java

         .. javamethod:: org.simgrid.s4u.Mutex.lock
         .. javamethod:: org.simgrid.s4u.Mutex.try_lock
         .. javamethod:: org.simgrid.s4u.Mutex.unlock
         .. javamethod:: org.simgrid.s4u.Mutex.get_owner

.. _API_s4u_Barrier:

================
⁣  Barrier
================

.. tabs::

   .. group-tab:: C++

      .. doxygenclass:: simgrid::s4u::Barrier

   .. group-tab:: Java

      .. javaclass:: org.simgrid.s4u.Barrier

   .. group-tab:: Python

      .. autoclass:: simgrid.Barrier

.. tabs::

   .. group-tab:: C++

      .. code-block:: C++

         #include <simgrid/s4u/Barrier.hpp>

      .. doxygentypedef:: BarrierPtr

      .. doxygenfunction:: simgrid::s4u::Barrier::create(unsigned int expected_actors)
      .. doxygenfunction:: simgrid::s4u::Barrier::wait()
      .. doxygenfunction:: simgrid::s4u::Barrier::to_string() const

   .. group-tab:: Python

      .. code-block:: Python

         from simgrid import Barrier
         barrier = Barrier(2)

      .. automethod:: simgrid.Barrier.__init__
      .. automethod:: simgrid.Barrier.wait

   .. group-tab:: C

      .. code-block:: C

         #include <simgrid/barrier.hpp>

      .. doxygentypedef:: sg_bar_t

      .. doxygenfunction:: sg_barrier_init(unsigned int count)
      .. doxygenfunction:: sg_barrier_destroy(sg_bar_t bar)
      .. doxygenfunction:: sg_barrier_wait(sg_bar_t bar)

   .. group-tab:: Java

      .. javamethod:: org.simgrid.s4u.Barrier.await
      .. javamethod:: org.simgrid.s4u.Barrier.create
      .. javamethod:: org.simgrid.s4u.Barrier.to_string

.. _API_s4u_ConditionVariable:

==========================
⁣  Condition variable
==========================

.. tabs::

   .. group-tab:: C++

      .. doxygenclass:: simgrid::s4u::ConditionVariable

   .. group-tab:: Java

      .. javaclass:: org.simgrid.s4u.ConditionVariable

Basic management
----------------

   .. tabs::

      .. group-tab:: C++

         .. code-block:: C++

            #include <simgrid/s4u/ConditionVariable.hpp>

         .. doxygentypedef:: ConditionVariablePtr

         .. doxygenfunction:: simgrid::s4u::ConditionVariable::create()

      .. group-tab:: C

         .. code-block:: C

            #include <simgrid/cond.h>

         .. doxygentypedef:: sg_cond_t
         .. doxygentypedef:: const_sg_cond_t
         .. doxygenfunction:: sg_cond_init
         .. doxygenfunction:: sg_cond_destroy

      .. group-tab:: Java

         .. javamethod:: org.simgrid.s4u.ConditionVariable.create

Waiting and notifying
---------------------

   .. tabs::

      .. group-tab:: C++

         .. doxygenfunction:: simgrid::s4u::ConditionVariable::notify_all()
         .. doxygenfunction:: simgrid::s4u::ConditionVariable::notify_one()
         .. doxygenfunction:: simgrid::s4u::ConditionVariable::wait(s4u::MutexPtr lock)
         .. doxygenfunction:: simgrid::s4u::ConditionVariable::wait(const std::unique_lock< s4u::Mutex > &lock)
         .. doxygenfunction:: simgrid::s4u::ConditionVariable::wait(const std::unique_lock< Mutex > &lock, P pred)
         .. doxygenfunction:: simgrid::s4u::ConditionVariable::wait_for(const std::unique_lock< s4u::Mutex > &lock, double duration)
         .. doxygenfunction:: simgrid::s4u::ConditionVariable::wait_for(const std::unique_lock< s4u::Mutex > &lock, std::chrono::duration< Rep, Period > duration)
         .. doxygenfunction:: simgrid::s4u::ConditionVariable::wait_until(const std::unique_lock< s4u::Mutex > &lock, const SimulationTimePoint< Duration > &timeout_time)
         .. doxygenfunction:: simgrid::s4u::ConditionVariable::wait_until(const std::unique_lock< s4u::Mutex > &lock, double timeout_time)

      .. group-tab:: C

         .. doxygenfunction:: sg_cond_notify_all
         .. doxygenfunction:: sg_cond_notify_one
         .. doxygenfunction:: sg_cond_wait
         .. doxygenfunction:: sg_cond_wait_for

      .. group-tab:: Java

         .. javamethod:: org.simgrid.s4u.ConditionVariable.notify_all
         .. javamethod:: org.simgrid.s4u.ConditionVariable.notify_one
         .. javamethod:: org.simgrid.s4u.ConditionVariable.await
         .. javamethod:: org.simgrid.s4u.ConditionVariable.await_for
         .. javamethod:: org.simgrid.s4u.ConditionVariable.await_until

.. _API_s4u_Semaphore:

==================
⁣  Semaphore
==================

.. tabs::

   .. group-tab:: C++

      .. doxygenclass:: simgrid::s4u::Semaphore

   .. group-tab:: Java

      .. javaclass:: org.simgrid.s4u.Semaphore

   .. group-tab:: Python

      .. autoclass:: simgrid.Semaphore

Basic management
----------------

   .. tabs::

      .. group-tab:: C++

         .. code-block:: C++

            #include <simgrid/s4u/Semaphore.hpp>

         .. doxygentypedef:: SemaphorePtr
         .. doxygenfunction:: simgrid::s4u::Semaphore::create(unsigned int initial_capacity)

      .. group-tab:: Python

         .. code-block:: Python

            from simgrid import Semaphore
            semaphore = Semaphore(1)
            # Automatically acquire the semaphore, and release it after leaving the scope.
            with semaphore:
                # Do something with the shared resource
                pass

         .. automethod:: simgrid.Semaphore.__init__

      .. group-tab:: C

         .. code-block:: C

            #include <simgrid/semaphore.h>

         .. doxygentypedef:: sg_sem_t
         .. cpp:type:: const s4u_Semaphore* const_sg_sem_t

            Pointer to a constant semaphore object.

         .. doxygenfunction:: sg_sem_init(int initial_value)
         .. doxygenfunction:: sg_sem_destroy(const_sg_sem_t sem)

      .. group-tab:: Java

         .. javamethod:: org.simgrid.s4u.Semaphore.create

Locking
-------

   .. tabs::

      .. group-tab:: C++

         .. doxygenfunction:: simgrid::s4u::Semaphore::acquire()
         .. doxygenfunction:: simgrid::s4u::Semaphore::acquire_timeout(double timeout)
         .. doxygenfunction:: simgrid::s4u::Semaphore::get_capacity() const
         .. doxygenfunction:: simgrid::s4u::Semaphore::release()
         .. doxygenfunction:: simgrid::s4u::Semaphore::would_block() const

      .. group-tab:: Python

         .. automethod:: simgrid.Semaphore.acquire
         .. automethod:: simgrid.Semaphore.acquire_timeout
         .. autoattribute:: simgrid.Semaphore.capacity
         .. automethod:: simgrid.Semaphore.release
         .. autoattribute:: simgrid.Semaphore.would_block

      .. group-tab:: C

         .. doxygenfunction:: sg_sem_acquire(sg_sem_t sem)
         .. doxygenfunction:: sg_sem_acquire_timeout(sg_sem_t sem, double timeout)
         .. doxygenfunction:: sg_sem_get_capacity(const_sg_sem_t sem)
         .. doxygenfunction:: sg_sem_release(sg_sem_t sem)
         .. doxygenfunction:: sg_sem_would_block(const_sg_sem_t sem)

      .. group-tab:: Java

         .. javamethod:: org.simgrid.s4u.Semaphore.acquire
         .. javamethod:: org.simgrid.s4u.Semaphore.acquire_timeout
         .. javamethod:: org.simgrid.s4u.Semaphore.get_capacity
         .. javamethod:: org.simgrid.s4u.Semaphore.release
         .. javamethod:: org.simgrid.s4u.Semaphore.would_block

.. _API_s4u_tracing_user_variables:

========================
Tracing user variables
========================

You can attach your own variables to the hosts and links of the platform, and trace their evolution along with the
other resource usage information. The simulation must be run with ``--cfg=tracing:yes`` (and probably
``--cfg=tracing/platform:yes``) for these variables to be traced. See the :ref:`examples <s4u_ex_tracing_user_variables>`.

.. tabs::

   .. group-tab:: C++

      .. code-block:: C++

         #include <simgrid/instr.h>

      .. doxygenfunction:: simgrid::instr::declare_host_variable
      .. doxygenfunction:: simgrid::instr::set_host_variable
      .. doxygenfunction:: simgrid::instr::add_host_variable
      .. doxygenfunction:: simgrid::instr::sub_host_variable
      .. doxygenfunction:: simgrid::instr::get_host_variables

      .. doxygenfunction:: simgrid::instr::declare_link_variable
      .. doxygenfunction:: simgrid::instr::set_link_variable(const std::string& link, const std::string& variable, double value, double time = simgrid_get_clock())
      .. doxygenfunction:: simgrid::instr::set_link_variable(const std::string& src, const std::string& dst, const std::string& variable, double value, double time = simgrid_get_clock())
      .. doxygenfunction:: simgrid::instr::add_link_variable(const std::string& link, const std::string& variable, double value, double time = simgrid_get_clock())
      .. doxygenfunction:: simgrid::instr::add_link_variable(const std::string& src, const std::string& dst, const std::string& variable, double value, double time = simgrid_get_clock())
      .. doxygenfunction:: simgrid::instr::sub_link_variable(const std::string& link, const std::string& variable, double value, double time = simgrid_get_clock())
      .. doxygenfunction:: simgrid::instr::sub_link_variable(const std::string& src, const std::string& dst, const std::string& variable, double value, double time = simgrid_get_clock())
      .. doxygenfunction:: simgrid::instr::get_link_variables

   .. group-tab:: Python

      .. autofunction:: simgrid.declare_host_variable
      .. autofunction:: simgrid.set_host_variable
      .. autofunction:: simgrid.add_host_variable
      .. autofunction:: simgrid.sub_host_variable
      .. autofunction:: simgrid.get_host_variables

      .. autofunction:: simgrid.declare_link_variable
      .. autofunction:: simgrid.set_link_variable
      .. autofunction:: simgrid.add_link_variable
      .. autofunction:: simgrid.sub_link_variable
      .. autofunction:: simgrid.get_link_variables

===============
Error reporting
===============

.. tabs::

   .. group-tab:: C++

      .. doxygenclass:: simgrid::Exception

      The following exceptions denote a problem in the simulated platform, and it is often useful to catch them.

      .. doxygenclass:: simgrid::CancelException
      .. doxygenclass:: simgrid::HostFailureException
      .. doxygenclass:: simgrid::NetworkFailureException
      .. doxygenclass:: simgrid::StorageFailureException
      .. doxygenclass:: simgrid::TimeoutException
      .. doxygenclass:: simgrid::VmFailureException

      The following errors denote a problem in the SimGrid tool itself. Most of the time, you should let these
      exception go, so that the simulation stops. But you may want to catch them, for example when you launch
      SimGrid from a python notebook and want to handle the problem accordingly.

      .. doxygenclass:: simgrid::AssertionError
      .. doxygenclass:: simgrid::ParseError
      .. doxygenclass:: simgrid::TracingError

   .. group-tab:: Python

      The following exceptions denote a problem in the simulated platform, and it is often useful to catch them.

      .. autoclass:: simgrid.CancelException
      .. autoclass:: simgrid.HostFailureException
      .. autoclass:: simgrid.NetworkFailureException
      .. autoclass:: simgrid.StorageFailureException
      .. autoclass:: simgrid.TimeoutException
      .. autoclass:: simgrid.VmFailureException

      The following errors denote a problem in the SimGrid tool itself. Most of the time, you should let these
      exception go, so that the simulation stops. But you may want to catch them, for example when you launch
      SimGrid from a python notebook and want to handle the problem accordingly.

      .. autoclass:: simgrid.AssertionError

   .. group-tab:: C

      .. doxygenenum:: sg_error_t


.. |hr| raw:: html

   <hr />
