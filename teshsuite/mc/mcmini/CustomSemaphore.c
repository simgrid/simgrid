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

#include "CustomSemaphore.h"

int custom_sem_init(custom_sem* sem, unsigned pshared, unsigned value)
{
  /* pshared ignored */
  pthread_mutex_init(&sem->mut, NULL);
  pthread_cond_init(&sem->cond, NULL);
  sem->value     = value;
  sem->wakeCount = 0;
  return 0;
}

int custom_sem_wait(custom_sem* sem)
{
  pthread_mutex_lock(&sem->mut);
  sem->value--;
  if (sem->value < 0) {
    while (sem->wakeCount < 1) {
      pthread_cond_wait(&sem->cond, &sem->mut);
    }
    sem->wakeCount--;
  }
  pthread_mutex_unlock(&sem->mut);
  return 0;
}

int custom_sem_post(custom_sem* sem)
{
  pthread_mutex_lock(&sem->mut);
  sem->value++;
  if (sem->value <= 0) {
    sem->wakeCount++;
    pthread_cond_signal(&sem->cond);
  }
  pthread_mutex_unlock(&sem->mut);
  return 0;
}
