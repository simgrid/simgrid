/* Copyright (c) 2017-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/3rd-party/catch.hpp"
#include "src/mc/explo/odpor/Execution.hpp"
#include "src/mc/explo/odpor/WakeupTree.hpp"
#include "src/mc/explo/odpor/odpor_forward.hpp"
#include "src/mc/explo/udpor/udpor_tests_private.hpp"

using namespace simgrid::mc;
using namespace simgrid::mc::odpor;
using namespace simgrid::mc::udpor;

static PartialExecution get_node_post_order_traversal(const WakeupTreeNode* node)
{

  PartialExecution traversal = {};
  for (auto const& child : node->get_ordered_children()) {
    auto recursive_traversal = get_node_post_order_traversal(child.get());
    traversal.insert(traversal.end(), recursive_traversal.begin(), recursive_traversal.end());
  }

  traversal.push_back(node->get_action());
  return traversal;
}

static PartialExecution get_tree_post_order_traversal(const WakeupTree& tree)
{

  PartialExecution traversal = {};
  for (auto const& child_aid : tree.get_direct_children_actors()) {
    auto const& child        = tree.get_node_after_actor(child_aid);
    auto recursive_traversal = get_node_post_order_traversal(child);
    traversal.insert(traversal.end(), recursive_traversal.begin(), recursive_traversal.end());
  }

  return traversal;
}

static void compare_tree(const WakeupTree& tree, const PartialExecution& seq)
{
  REQUIRE(get_tree_post_order_traversal(tree) == seq);
}

static void test_tree_empty(const WakeupTree& tree)
{
  REQUIRE(tree.empty());
  REQUIRE_FALSE(tree.get_min_single_process_node().has_value());
  REQUIRE_FALSE(tree.get_min_single_process_actor().has_value());
  REQUIRE(get_tree_post_order_traversal(tree) == PartialExecution());
}

TEST_CASE("simgrid::mc::odpor::WakeupTree: Constructing Trees")
{
  SECTION("Constructing empty trees")
  {
    test_tree_empty(WakeupTree());
  }

  SECTION("Testing subtree creation and manipulation")
  {
    // Here, we make everything dependent. This will ensure that each unique sequence
    // inserted into the tree never "eventually looks like"
    const TransitionPtr a0 = new DependentAction(Transition::Type::UNKNOWN, 1u);
    const TransitionPtr a1 = new DependentAction(Transition::Type::UNKNOWN, 2u);
    const TransitionPtr a2 = new DependentAction(Transition::Type::UNKNOWN, 3u);
    const TransitionPtr a3 = new DependentAction(Transition::Type::UNKNOWN, 4u);
    const TransitionPtr a4 = new DependentAction(Transition::Type::UNKNOWN, 5u);
    const TransitionPtr a5 = new DependentAction(Transition::Type::UNKNOWN, 6u);

    Execution execution;
    execution.push_transition(a0);
    execution.push_transition(a1);
    execution.push_transition(a2);
    execution.push_transition(a3);
    execution.push_transition(a4);
    execution.push_transition(a5);

    // The tree is as follows:
    //                  {}
    //               /     /
    //             a1       a4
    //           /    /       /
    //          a2    a3       a2
    //         /     /   /      /
    //        a3    a2   a5     a1
    //       /     /             /
    //      a4    a4             a3
    //
    // Recall that new nodes (in this case the one with
    // action `a2`) are added such that they are "greater than" (under
    // the tree's `<` relation) all those that exist under the given parent
    WakeupTree tree;
    REQUIRE(tree.insert({a1, a2, a3, a4}) == InsertionResult::root);
    tree.insert({a1, a3, a2, a4});
    tree.insert({a1, a3, a2, a4, a5});
    tree.insert({a1, a3, a5});
    tree.insert({a4, a2, a1, a3});
    REQUIRE(get_tree_post_order_traversal(tree) == PartialExecution{a4, a3, a2, a4, a2, a5, a3, a1, a3, a1, a2, a4});

    SECTION("Moving the first single-process subtree")
    {
      // Prior to removal, the first `a1` was the first single-process node
      REQUIRE(tree.get_min_single_process_node().has_value());
      REQUIRE(tree.get_min_single_process_actor().has_value());
      REQUIRE(tree.get_min_single_process_actor().value() == a1->aid_.value());

      auto subtree_a1 = tree.get_first_subtree();

      // Now the first `a4` is
      REQUIRE(tree.get_min_single_process_node().has_value());
      REQUIRE(tree.get_min_single_process_actor().has_value());
      REQUIRE(tree.get_min_single_process_actor().value() == a4->aid_.value());
      compare_tree(subtree_a1, {a4, a3, a2, a4, a2, a5, a3});
      compare_tree(tree, {a3, a1, a2, a4});
      tree.get_first_subtree();

      // At this point, we've removed each single-process subtree, so
      // the tree should be empty
      REQUIRE(tree.empty());
    }

    SECTION("Removing the first single-process subtree from an empty tree has no effect")
    {
      WakeupTree empty_tree;
      test_tree_empty(empty_tree);

      empty_tree.get_first_subtree();

      // There should be no effect: the tree should still be empty
      // and the function should have no effect
      test_tree_empty(empty_tree);
    }
  }
}

TEST_CASE("simgrid::mc::odpor::WakeupTree: Testing Insertion for Empty Executions")
{
  SECTION("Following an execution")
  {
    // We imagine the following completed execution `E`
    // consisting of executing actions a0-a3. Execution
    // `E` is the first such maximal execution explored
    // by ODPOR, which implies that a) all sleep sets are
    // empty and b) all wakeup trees (i.e. for each prefix) consist of the root
    // node with a single leaf containing the action
    // taken, save for the wakeup tree of the execution itself
    // which is empty.

    // We first notice that there's a reversible race between
    // events 0 and 3.

    const TransitionPtr a0 = new DependentAction(Transition::Type::UNKNOWN, 3u);
    const TransitionPtr a1 = new IndependentAction(Transition::Type::UNKNOWN, 4u);
    const TransitionPtr a2 = new ConditionallyDependentAction(Transition::Type::UNKNOWN, 1u);
    const TransitionPtr a3 = new ConditionallyDependentAction(Transition::Type::UNKNOWN, 4u);
    const TransitionPtr a4 = new DependentAction(Transition::Type::UNKNOWN, 2u);

    Execution execution;
    execution.push_transition(a0);
    execution.push_transition(a1);
    execution.push_transition(a2);
    execution.push_transition(a3);
    execution.push_transition(a4);

    REQUIRE(execution.get_racing_events_of(2) == std::list<Execution::EventHandle>{0});
    REQUIRE(execution.get_racing_events_of(3) == std::list<Execution::EventHandle>{0});

    WakeupTree tree;

    SECTION("Attempting to insert the empty sequence into an empty tree should have no effect")
    {
      tree.insert({});
      test_tree_empty(tree);
    }

    // First, we initialize the tree to how it looked prior
    // to the insertion of the race.
    tree.insert({a0});

    // Then, after insertion, we ensure that the node was
    // indeed added to the tree.
    tree.insert({a1, a3});
    compare_tree(tree, {a0, a3, a1});

    SECTION("Attempting to re-insert the same EXACT sequence should have no effect")
    {
      tree.insert({a1, a3});
      compare_tree(tree, {a0, a3, a1});
    }

    SECTION("Attempting to re-insert an equivalent sequence should have no effect")
    {
      // a3 and a1 are interchangeable since `a1` is independent with everything.
      // Since we found an equivalent sequence that is a leaf, nothing should result..
      tree.insert({a3, a1});
      compare_tree(tree, {a0, a3, a1});
    }

    SECTION("Attempting to insert the empty sequence should have no effect")
    {
      tree.insert({});
      compare_tree(tree, {a0, a3, a1});
    }

    SECTION("Inserting an extension should create a branch point")
    {
      // `a1.a2` shares the same `a1` prefix as `a1.a3`. Thus, the tree
      // should now look as follows:
      //
      //                 {}
      //               /    /
      //             a0     a1
      //                   /   /
      //                  a3   a4
      //
      // Recall that new nodes (in this case the one with
      // action `a2`) are added such that they are "greater than" (under
      // the tree's `<` relation) all those that exist under the given parent.
      tree.insert({a1, a4});
      compare_tree(tree, {a0, a3, a4, a1});
    }

    SECTION("Inserting an equivalent sequence to a leaf should preserve the tree as-is")
    {
      // `a1.a2` is equivalent to `a1.a3` since `a2` and `a3` are independent
      // (`E ⊢ p ◊ w` where `p := proc(a2)` and `w := a3`). Thus, the tree
      // should now STILL look as follows:
      //
      //                 {}
      //               /    /
      //             a0     a1
      //                   /
      //                  a3
      //
      // Recall that new nodes (in this case the one with
      // action `a2`) are added such that they are "greater than" (under
      // the tree's `<` relation) all those that exist under the given parent.
      tree.insert({a1, a3});
      compare_tree(tree, {a0, a3, a1});
    }

  SECTION("Performing Arbitrary Insertions")
  {
    const TransitionPtr b0 = new DependentAction(Transition::Type::UNKNOWN, 2u);
    const TransitionPtr b1 = new IndependentAction(Transition::Type::UNKNOWN, 4u);
    const TransitionPtr b2 = new ConditionallyDependentAction(Transition::Type::UNKNOWN, 3u);
    const TransitionPtr b3 = new DependentAction(Transition::Type::UNKNOWN, 1u);
    const TransitionPtr b4 = new IndependentAction(Transition::Type::UNKNOWN, 2u);
    const TransitionPtr b5 = new ConditionallyDependentAction(Transition::Type::UNKNOWN, 4u);
    WakeupTree tree2;

    SECTION("Attempting to insert the empty sequence into an empty tree2 should have no effect")
    {
      tree2.insert({});
      test_tree_empty(tree2);
    }

    SECTION("Attempting to re-insert the same sequence multiple times should have no extra effect")
    {
      tree2.insert({b4});
      tree2.insert({b4});
      tree2.insert({b4});
      compare_tree(tree2, {b4});
    }

    SECTION("Attempting to insert an independent sequence same should have no extra effect")
    {
      // b4 and b1 are independent actions. Intuitively, then, we need only
      // search one ordering of the two actions. The wakeup tree2 handles
      // this by computing the `~` relation. The relation itself determines
      // whether the `b1` is an initial of `b3`, which it is not. It then
      // checks whether `b1` is independent with everything in the sequence
      // (in this case, consisting only of `b1`) which IS true. Since `b4`
      // is already a leaf node of the tree2, it suffices to only have `b4`
      // in this tree2 to guide ODPOR.
      tree2.insert({b4});
      tree2.insert({b1});
      compare_tree(tree2, {b4});
    }

    SECTION(
        "Attempting to insert a progression of executions should have no extra effect when the first process is a leaf")
    {
      // All progressions starting with `b0` are effectively already accounted
      // for by inserting `b0` since we `b0` "can always be made to look like"
      // (viz. the `~` relation) `b0.*` where `*` is some sequence of actions
      tree2.insert({b0});
      tree2.insert({b0, b3});
      tree2.insert({b0, b3, b2});
      tree2.insert({b0, b3, b2, b4});
      tree2.insert({b0, b3, b2, b4});
      compare_tree(tree2, {b0});
    }

    SECTION("Stress test with multiple branch points: `~_E` with different looking sequences")
    {
      // After the insertions below, the tree2 looks like the following:
      //                {}
      //              /    /
      //            b0     b2
      //                 /  |   /
      //               b0  b3   b5
      tree2.insert({b0});
      tree2.insert({b2, b0});
      tree2.insert({b2, b3});
      tree2.insert({b2, b5});
      compare_tree(tree2, {b0, b0, b3, b5, b2});
      SECTION("Adding more stress")
      {
        // In this case, `b2` and `b1` can be interchanged with each other.
        // Thus `b2.b1 == b1.b2`. Since there is already an interior node
        // containing `b2`, we attempt to add the what remains (viz. `b1`) to the
        // series. HOWEVER: we notice that `b2.b5` is "eventually equivalent to"
        // (that is `~` with) `b1.b2` since `b2` is an initial of the latter and
        // `b1` and `b5` are independent of each other.
        tree2.insert({b1, b2});
        compare_tree(tree2, {b0, b0, b3, b5, b2});

        // With b3.b0, we notice that starting a sequence with `b3` is
        // always different than starting one with either `b0` or
        //
        // After the insertion, the tree2 looks like the following:
        //                     {}
        //              /     /        /
        //            b0     b2        b3
        //                 /  |  \     |
        //               b0  b3  b5    b0
        tree2.insert({b3, b0});
        compare_tree(tree2, {b0, b0, b3, b5, b2, b0, b3});
      }
    }
  }

  SECTION("Insertion with more subtle equivalents")
  {
    const TransitionPtr cd_1 = new ConditionallyDependentAction(Transition::Type::UNKNOWN, 1u);
    const TransitionPtr i_2  = new IndependentAction(Transition::Type::UNKNOWN, 2u);
    const TransitionPtr i_3  = new IndependentAction(Transition::Type::UNKNOWN, 3u);
    const TransitionPtr d_1  = new DependentAction(Transition::Type::UNKNOWN, 1u);
    const TransitionPtr d_2  = new DependentAction(Transition::Type::UNKNOWN, 2u);
    WakeupTree complex_tree;
    // After the insertions below, the tree looks like the following:
    //                              {}
    //                           /     /
    //                       cd_1      i_2
    //                       /            /
    //                    i_2              d_2
    //                   /                  /
    //                 d_1                 cd_1
    //                 /                 /      /
    //               i_3               d_1      i_3
    //              /                  /          /
    //            d_2                i_3          d_2
    //            /                  /              /
    //          d_2                d_2              d_1
    //
    // d_1.i_3.d_2 is equivalent to i_3.d_2.d_1
    complex_tree.insert({cd_1, i_2, d_1, i_3, d_2, d_2});
    complex_tree.insert({i_2, d_2, cd_1, d_1, i_3, d_2});
    complex_tree.insert({i_2, d_2, cd_1, i_3, d_2, d_1});
    compare_tree(complex_tree, {d_2, d_2, i_3, d_1, i_2, cd_1, d_2, i_3, d_1, d_1, d_2, i_3, cd_1, d_2, i_2});

    // Here we note that the sequence that we are attempting to insert, viz.
    //
    //    i_3.i_2.d_2.cd_1.d_2.d_1
    //
    // is already equivalent to
    //
    //    i_2.d_2.cd_1.i_3.d_2.d_1
    complex_tree.insert({i_3, i_2, d_2, cd_1, d_2, d_1});
    compare_tree(complex_tree, {d_2, d_2, i_3, d_1, i_2, cd_1, d_2, i_3, d_1, d_1, d_2, i_3, cd_1, d_2, i_2});

    // Here we note that the sequence that we are attempting to insert, viz.
    //
    //    i_2.d_2.cd_1.d_1.i_3
    //
    // is already equivalent to
    //
    //    i_2.d_2.cd_1.i_3.d_2.d_1
    complex_tree.insert({i_2, d_2, cd_1, d_1, i_3});
    compare_tree(complex_tree, {d_2, d_2, i_3, d_1, i_2, cd_1, d_2, i_3, d_1, d_1, d_2, i_3, cd_1, d_2, i_2});

    // Here we note that the sequence that we are attempting to insert, viz.
    //
    //    i_2.d_2.cd_1
    //
    // is accounted for by an interior node of the tree. Since there is no
    // "extra" portions that are different from what is already
    // contained in the tree, nothing is added and the tree stays the same
    complex_tree.insert({i_2, d_2, cd_1});
    compare_tree(complex_tree, {d_2, d_2, i_3, d_1, i_2, cd_1, d_2, i_3, d_1, d_1, d_2, i_3, cd_1, d_2, i_2});
  }
  }
}
