/* Copyright (C) 2022, Maxwell Pirtle, Luka Jovanovic, Gene Cooperman
 * (pirtle.m@northeastern.edu, jovanovic.l@northeastern.edu, gene@ccs.neu.edu)
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#ifndef MCMINI_CUSTOMSEMAPHORE_H
#define MCMINI_CUSTOMSEMAPHORE_H

#include <pthread.h>

typedef struct custom_cond {
  unsigned wakeCount; /* Number of waiters */
  int value;          /* Semaphore count */
  pthread_mutex_t mut;
  pthread_cond_t cond;
} custom_sem;

int custom_sem_init(custom_sem*, unsigned, unsigned);
int custom_sem_wait(custom_sem*);
int custom_sem_post(custom_sem*);

#endif // MCMINI_CUSTOMSEMAPHORE_H
