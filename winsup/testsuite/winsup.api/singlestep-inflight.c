/* singlestep-inflight.c

   This file is part of Cygwin.

   This software is a copyrighted work licensed under the terms of the
   Cygwin license.  Please consult the file "CYGWIN_LICENSE" for
   details.

   Test that a single step which is still in flight when interrupt_now()
   gives up waiting is handled by Cygwin's permanent vectored exception
   handler.  No Cygwin test hooks are needed; the test uses only Win32
   thread and exception APIs.

   The child registers its own vectored exception handler ahead of Cygwin's
   (AddVectoredExceptionHandler (1, ...)).  On the first STATUS_SINGLE_STEP
   of the target thread that handler calls Sleep (100), well beyond the
   10 ms wait of _cygtls::interrupt_now(), and then returns
   EXCEPTION_CONTINUE_SEARCH.

   Without a permanent handler, interrupt_now() times out, removes the
   temporary VEH it registered for the step, and returns.  When the sleeping
   handler returns, no handler is left for the single step, so the process
   dies with STATUS_SINGLE_STEP (0x80000004).  With the fix, Cygwin's
   handler stays registered and consumes the step after the sleeping handler
   returns; the process survives and the signal is delivered.

   The scenario runs in a child process forked from the parent, so the
   parent reads the real wait status of the child.  Exit status 0 is a pass,
   1 a failure, 77 a skip when our VEH did not get to see the single step
   before Cygwin's handler ran (for a DLL whose handler is registered ahead
   of ours, the in-flight delay was not exercised).  */

#define _WIN32_WINNT 0x0600
#include <windows.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <time.h>

static volatile LONG slept;
static volatile int target_ready;
static volatile int delivered;

static void
usr1_handler (int sig)
{
  (void) sig;
  delivered = 1;
}

static LONG CALLBACK
early_veh (EXCEPTION_POINTERS *ep)
{
  if (ep->ExceptionRecord->ExceptionCode == (DWORD) STATUS_SINGLE_STEP
      && InterlockedCompareExchange (&slept, 1, 0) == 0)
    Sleep (100);		/* delay Cygwin's VEH past the 10 ms wait */
  return EXCEPTION_CONTINUE_SEARCH;
}

static void *
target (void *arg)
{
  (void) arg;
  while (!delivered)
    target_ready = 1;		/* pure user code, no Cygwin calls */
  return NULL;
}

static int
child (void)
{
  struct sigaction sa;

  memset (&sa, 0, sizeof sa);
  sa.sa_handler = usr1_handler;
  if (sigaction (SIGUSR1, &sa, NULL) < 0)
    return 2;

  if (!AddVectoredExceptionHandler (1, early_veh))
    return 2;

  pthread_t t;
  if (pthread_create (&t, NULL, target, NULL) != 0)
    return 2;
  while (!target_ready)
    usleep (1);

  pthread_kill (t, SIGUSR1);

  struct timespec tv0, tv1;
  clock_gettime (CLOCK_MONOTONIC, &tv0);
  while (!delivered)
    {
      clock_gettime (CLOCK_MONOTONIC, &tv1);
      double elapsed =
	(tv1.tv_sec - tv0.tv_sec) + (tv1.tv_nsec - tv0.tv_nsec) * 1e-9;
      if (elapsed > 3.0)
	return 3;
      usleep (1);
    }
  pthread_join (t, NULL);
  if (slept != 1)
    /* Our VEH did not get the single step before Cygwin's handler ran: the
       in-flight delay was not exercised on this DLL. */
    return 77;
  return 0;
}

static int
parent (pid_t pid)
{
  int st;
  waitpid (pid, &st, 0);
  if (!WIFEXITED (st))
    {
      printf ("FAIL: child did not exit normally (status 0x%x)\n",
	      (unsigned) st);
      return 1;
    }
  int code = WEXITSTATUS (st);
  if (code == 0)
    {
      printf ("PASS: child survived the in-flight single step\n");
      return 0;
    }
  if (code == 77)
    {
      printf ("SKIP: our VEH was not ahead of Cygwin's single-step handling\n");
      return 77;
    }
  printf ("FAIL: child exit code %d\n", code);
  return 1;
}

int
main (int argc, char **argv)
{
  (void) argc;
  (void) argv;
  pid_t pid = fork ();
  if (pid)
    return parent (pid);
  return child ();
}
