/* singlestep-timeout.c

   This file is part of Cygwin.

   This software is a copyrighted work licensed under the terms of the
   Cygwin license.  Please consult the file "CYGWIN_LICENSE" for
   details.

   Test that a single step which is still in flight when interrupt_now()
   times out is still consumed with the fix.  No Cygwin test hooks are
   needed; the test uses only Win32 thread and exception APIs.

   The child runs a target thread that spins in its own code and a sender
   thread which repeatedly sends it SIGUSR1, one signal at a time.  The
   main thread suspends the target in a loop until GetThreadContext()
   shows TF set, keeps the target suspended for 100 ms, well beyond the
   10 ms wait of _cygtls::interrupt_now(), and raises it to TIME_CRITICAL
   before resuming it.  The old code removes the temporary VEH it
   registered for the step when the wait times out; the target then
   executes the pending single step with TF still set and no handler, and
   dies with STATUS_SINGLE_STEP (0x80000004).  With the fix, the permanent
   VEH is still registered and consumes the step, and the signal is
   delivered.

   The scenario runs in a child process forked from the parent, so the
   parent reads the real wait status of the child.  Exit status 0 is a
   pass, 1 a failure, 77 a skip when the target could not be caught
   suspended with TF set (the scenario was not exercised on this DLL).  */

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

static volatile DWORD target_tid;
static volatile int target_ready;
static volatile int target_stop;
static volatile int send_stop;
static volatile int sent;
static volatile int delivered;
static pthread_t target_thread;
static HANDLE target_handle;

static void
usr1_handler (int sig)
{
  (void) sig;
  /* The target was raised to TIME_CRITICAL before it was resumed, so give
     the CPU back to the other threads once the handler ran. */
  SetThreadPriority (GetCurrentThread (), THREAD_PRIORITY_NORMAL);
  delivered++;
}

static void *
target (void *arg)
{
  (void) arg;
  target_tid = GetCurrentThreadId ();
  target_ready = 1;
  while (!target_stop)
    ;				/* pure user code, no Cygwin calls */
  return NULL;
}

static void *
sender (void *arg)
{
  (void) arg;
  while (!send_stop)
    {
      int s = sent + 1;
      sent = s;
      pthread_kill (target_thread, SIGUSR1);
      while (!send_stop && delivered < s)
	;			/* wait until this signal was handled */
    }
  return NULL;
}

static int
child (void)
{
  struct sigaction sa;

  /* Pin the child to one CPU so that, once the target is resumed at
     TIME_CRITICAL, it executes the pending single step before the signal
     thread gets a chance to suspend it again and register a fresh VEH. */
  DWORD_PTR process_mask, system_mask;
  if (GetProcessAffinityMask (GetCurrentProcess (), &process_mask,
			      &system_mask)
      && process_mask)
    SetProcessAffinityMask (GetCurrentProcess (),
			    process_mask & (0 - process_mask));

  memset (&sa, 0, sizeof sa);
  sa.sa_handler = usr1_handler;
  if (sigaction (SIGUSR1, &sa, NULL) < 0)
    return 2;

  if (pthread_create (&target_thread, NULL, target, NULL) != 0)
    return 2;
  while (!target_ready)
    usleep (1);

  target_handle = OpenThread (THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT
			      | THREAD_SET_CONTEXT | THREAD_SET_INFORMATION
			      | THREAD_QUERY_INFORMATION,
			      FALSE, target_tid);
  if (!target_handle)
    return 2;

  pthread_t sender_thread;
  if (pthread_create (&sender_thread, NULL, sender, NULL) != 0)
    return 2;

  /* Catch the target suspended with TF set by interrupt_now() and keep it
     suspended for well over the 10 ms wait.  Loop until caught (or give up). */
  int caught = 0;
  ULONGLONG t0 = GetTickCount64 ();
  while (GetTickCount64 () - t0 < 5000)
    {
      if (SuspendThread (target_handle) == (DWORD) -1)
	continue;
      CONTEXT c;
      memset (&c, 0, sizeof c);
      c.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
      if (GetThreadContext (target_handle, &c) && (c.EFlags & 0x100))
	{
	  caught = 1;
	  break;		/* keep our suspension */
	}
      ResumeThread (target_handle);
    }

  send_stop = 1;
  pthread_join (sender_thread, NULL);

  if (!caught)
    {
      target_stop = 1;
      ResumeThread (target_handle);
      pthread_join (target_thread, NULL);
      return 77;
    }

  /* Let the signal thread's timeout path (if any) run to completion. */
  Sleep (100);

  /* Make sure the target runs immediately on release, without giving the
     signal thread a chance to suspend it and set up a fresh VEH first. */
  SetThreadPriority (target_handle, THREAD_PRIORITY_TIME_CRITICAL);

  int before = delivered;
  /* Release the target: it resumes with TF set and no VEH on a buggy DLL. */
  ResumeThread (target_handle);

  ULONGLONG t1 = GetTickCount64 ();
  while (delivered == before && GetTickCount64 () - t1 < 3000)
    Sleep (1);

  int ok = delivered > before;
  target_stop = 1;
  pthread_join (target_thread, NULL);
  return ok ? 0 : 3;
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
      printf ("PASS: signal delivered after delayed single step\n");
      return 0;
    }
  if (code == 77)
    {
      printf ("SKIP: could not catch target suspended with TF set\n");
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
