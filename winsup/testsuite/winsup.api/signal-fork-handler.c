/* signal-fork-handler.c

   This file is part of Cygwin.

   This software is a copyrighted work licensed under the terms of the
   Cygwin license.  Please consult the file "CYGWIN_LICENSE" for
   details.

   Test that a signal handler which interrupted a thread in its own code can
   call fork() and return, in the parent and in the child.

   The handler ran inside the Windows exception dispatcher after the single
   step of interrupt_now().  The parent returned from it, but the forked
   child was terminated with STATUS_STACK_BUFFER_OVERRUN and exit status
   127 instead.

   The scenario runs in a child process forked from the parent, so the
   parent reads the real wait status of the child.  Exit status 0 is a
   pass, 1 a failure.  */

#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>

static volatile int target_ready;
static volatile int delivered;
static volatile pid_t forked = -1;
static pthread_t main_thread;

static void
usr1_handler (int sig)
{
  (void) sig;
  forked = fork ();
  delivered = 1;
}

static void *
sender (void *arg)
{
  (void) arg;
  while (!target_ready)
    usleep (1);
  pthread_kill (main_thread, SIGUSR1);
  return NULL;
}

/* Wait status of PID, which is killed after SECONDS so that a failure cannot
   hang the test run. */
static int
wait_status (pid_t pid, int seconds)
{
  int st, i;

  for (i = 0; i < seconds * 100; ++i)
    {
      if (waitpid (pid, &st, WNOHANG) == pid)
	return st;
      usleep (10000);
    }
  kill (pid, SIGKILL);
  waitpid (pid, &st, 0);
  return st;
}

static int
child (void)
{
  struct sigaction sa;
  pthread_t t;
  int st;

  memset (&sa, 0, sizeof sa);
  sa.sa_handler = usr1_handler;
  if (sigaction (SIGUSR1, &sa, NULL) < 0)
    return 2;
  main_thread = pthread_self ();
  if (pthread_create (&t, NULL, sender, NULL) != 0)
    return 2;
  while (!delivered)
    target_ready = 1;		/* pure user code, no Cygwin calls */

  if (forked == 0)
    return 0;			/* the child of the fork() in the handler */
  if (forked < 0)
    return 2;
  st = wait_status (forked, 3);
  if (st != 0)
    {
      printf ("forked child status 0x%x\n", (unsigned) st);
      return 1;
    }
  return 0;
}

static int
parent (pid_t pid)
{
  int st = wait_status (pid, 5);

  if (WIFEXITED (st) && WEXITSTATUS (st) == 0)
    {
      printf ("PASS: fork in the signal handler returned twice\n");
      return 0;
    }
  printf ("FAIL: child status 0x%x\n", (unsigned) st);
  return 1;
}

int
main (void)
{
  pid_t pid = fork ();

  if (pid < 0)
    return 1;
  return pid ? parent (pid) : child ();
}
