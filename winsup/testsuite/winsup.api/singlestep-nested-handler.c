/* singlestep-nested-handler.c

   This file is part of Cygwin.

   This software is a copyrighted work licensed under the terms of the
   Cygwin license.  Please consult the file "CYGWIN_LICENSE" for
   details.

   Test that a signal is still delivered to a thread that runs only its own
   code when a vectored exception handler registered ahead of Cygwin's
   raises and resolves an exception of its own while it is looking at the
   single step of interrupt_now().

   The nested exception passes through the vectored handlers while the
   delivery is still armed.  Taking it for the step runs the signal handler
   at once and leaves the real step unhandled, so the process dies with
   STATUS_SINGLE_STEP.  Two cases:

   continued: the handler raises an exception with RaiseException() and
	      continues it itself, so Cygwin's continue handler sees it.
   seh:       the handler calls OutputDebugStringA(), whose exception is
	      handled by a frame-based handler, after Cygwin's vectored
	      handler has seen it.

   Each case runs in a child process forked from the parent, so the parent
   reads the real wait status of the child.  Exit status 0 is a pass, 1 a
   failure, 77 a skip when no single step reached our handler (the scenario
   was not exercised on this DLL).  */

#define _WIN32_WINNT 0x0600
#include <windows.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>

#define APP_EXCEPTION 0xe0000451

static int continued;
static volatile LONG stepped;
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
  DWORD code = ep->ExceptionRecord->ExceptionCode;

  if (code == (DWORD) STATUS_SINGLE_STEP
      && InterlockedCompareExchange (&stepped, 1, 0) == 0)
    {
      if (continued)
	RaiseException (APP_EXCEPTION, 0, 0, NULL);
      else
	OutputDebugStringA ("nested");
    }
  else if (code == APP_EXCEPTION)
    return EXCEPTION_CONTINUE_EXECUTION;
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
  pthread_t t;
  int i;

  memset (&sa, 0, sizeof sa);
  sa.sa_handler = usr1_handler;
  if (sigaction (SIGUSR1, &sa, NULL) < 0)
    return 2;
  if (!AddVectoredExceptionHandler (1, early_veh))
    return 2;
  if (pthread_create (&t, NULL, target, NULL) != 0)
    return 2;
  while (!target_ready)
    usleep (1);

  pthread_kill (t, SIGUSR1);
  for (i = 0; !delivered && i < 200; ++i)
    usleep (10000);
  if (!delivered)
    return 3;
  /* The signal handler can run before the step has been dealt with, so wait
     for the target to get out of it. */
  pthread_join (t, NULL);
  return stepped ? 0 : 77;
}

static int
parent (pid_t pid, const char *name)
{
  int st, i;

  /* Bounded, so that a failure cannot hang the test run. */
  for (i = 0; i < 400 && waitpid (pid, &st, WNOHANG) != pid; ++i)
    usleep (10000);
  if (i == 400)
    {
      kill (pid, SIGKILL);
      waitpid (pid, &st, 0);
    }

  if (WIFEXITED (st) && WEXITSTATUS (st) == 0)
    {
      printf ("PASS: %s: signal delivered\n", name);
      return 0;
    }
  if (WIFEXITED (st) && WEXITSTATUS (st) == 77)
    {
      printf ("SKIP: %s: no single step reached our handler\n", name);
      return 77;
    }
  printf ("FAIL: %s: child status 0x%x\n", name, (unsigned) st);
  return 1;
}

int
main (void)
{
  static const char *const name[] = { "continued", "seh" };
  int failed = 0, skipped = 0;

  for (continued = 1; continued >= 0; --continued)
    {
      pid_t pid = fork ();
      if (pid < 0)
	return 1;
      if (!pid)
	return child ();
      int ret = parent (pid, name[!continued]);
      failed += ret == 1;
      skipped += ret == 77;
      fflush (stdout);		/* not to be repeated by the next child */
    }
  return failed ? 1 : skipped == 2 ? 77 : 0;
}
