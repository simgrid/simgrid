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

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#define NUM_LOOP 2

pthread_mutex_t mutex;
pthread_cond_t cond;

int num_readers  = 0;
int num_writer1s = 0;
int num_writer2s = 0;

int num_readers_waiting  = 0;
int num_writer1s_waiting = 0;
int num_writer2s_waiting = 0;

int DEBUG = 0;

static int read_condition()
{
  return (num_writer1s - num_writer1s_waiting) == 0 && (num_writer2s - num_writer2s_waiting) == 0;
}

static int write1_condition()
{
  return (num_readers - num_readers_waiting) == 0 && (num_writer2s - num_writer2s_waiting) == 0 &&
         (num_writer1s - num_writer1s_waiting) == 1;
}

static int write2_condition()
{
  return (num_readers - num_readers_waiting) == 0 && (num_writer1s - num_writer1s_waiting) == 0 &&
         (num_writer2s - num_writer2s_waiting) == 1;
}

static void* reader(void* unused)
{
  for (int i = 0; i < NUM_LOOP; i++) {
    pthread_mutex_lock(&mutex);
    num_readers++;
    while (!read_condition()) {
      num_readers_waiting++;
      pthread_cond_wait(&cond, &mutex);
      num_readers_waiting--;
    }
    pthread_mutex_unlock(&mutex);
    if (DEBUG)
      printf("reader is reading\n");
    pthread_mutex_lock(&mutex);
    num_readers--;
    pthread_cond_broadcast(&cond);
    pthread_mutex_unlock(&mutex);
  }
  return NULL;
}

static void* writer1(void* unused)
{
  for (int i = 0; i < NUM_LOOP; i++) {
    pthread_mutex_lock(&mutex);
    num_writer1s++;
    while (!write1_condition()) {
      num_writer1s_waiting++;
      pthread_cond_wait(&cond, &mutex);
      num_writer1s_waiting--;
    }
    pthread_mutex_unlock(&mutex);
    if (DEBUG)
      printf("writer1 is writing\n");
    pthread_mutex_lock(&mutex);
    num_writer1s--;
    pthread_cond_broadcast(&cond);
    pthread_mutex_unlock(&mutex);
  }
  return NULL;
}

static void* writer2(void* unused)
{
  for (int i = 0; i < NUM_LOOP; i++) {
    pthread_mutex_lock(&mutex);
    num_writer2s++;
    while (!write2_condition()) {
      num_writer2s_waiting++;
      pthread_cond_wait(&cond, &mutex);
      num_writer2s_waiting--;
    }
    pthread_mutex_unlock(&mutex);
    if (DEBUG)
      printf("writer2 is writing\n");
    pthread_mutex_lock(&mutex);
    num_writer2s--;
    pthread_cond_broadcast(&cond);
    pthread_mutex_unlock(&mutex);
  }
  return NULL;
}

int main(int argc, char* argv[])
{
  if (argc != 5) {
    printf("Usage: %s NUM_READERS NUM_TYPE1_WRITERS NUM_TYPE2_WRITERS DEBUG\n", argv[0]);
    return 1;
  }

  int NUM_READERS       = atoi(argv[1]);
  int NUM_TYPE1_WRITERS = atoi(argv[2]);
  int NUM_TYPE2_WRITERS = atoi(argv[3]);
  DEBUG                 = atoi(argv[4]);

  pthread_t read_thread[NUM_READERS];
  pthread_t write1_thread[NUM_TYPE1_WRITERS];
  pthread_t write2_thread[NUM_TYPE2_WRITERS];
  pthread_mutex_init(&mutex, NULL);
  pthread_cond_init(&cond, NULL);

  int i;

  for (i = 0; i < NUM_READERS; i++) {
    pthread_create(&read_thread[i], NULL, reader, NULL);
  }
  for (i = 0; i < NUM_TYPE1_WRITERS; i++) {
    pthread_create(&write1_thread[i], NULL, writer1, NULL);
  }
  for (i = 0; i < NUM_TYPE2_WRITERS; i++) {
    pthread_create(&write2_thread[i], NULL, writer2, NULL);
  }

  for (i = 0; i < NUM_READERS; i++) {
    pthread_join(read_thread[i], NULL);
  }
  for (i = 0; i < NUM_TYPE1_WRITERS; i++) {
    pthread_join(write1_thread[i], NULL);
  }
  for (i = 0; i < NUM_TYPE2_WRITERS; i++) {
    pthread_join(write2_thread[i], NULL);
  }

  return 0;
}
