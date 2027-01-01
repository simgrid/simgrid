/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* A library loaded by thread-local-dlopen after its first memory access, with a thread-local variable */

_Thread_local int mine;

void set_mine(int value);
void set_mine(int value)
{
  mine = value;
}
