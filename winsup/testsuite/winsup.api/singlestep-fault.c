/* singlestep-fault.c

   This file is part of Cygwin.

   This software is a copyrighted work licensed under the terms of the
   Cygwin license.  Please consult the file "CYGWIN_LICENSE" for
   details.

   Test that signals are still delivered to a thread which faults all the
   time, while a vectored exception handler registered ahead of Cygwin's
   resolves each fault.  A signal then often finds the thread while Windows
   is dispatching a fault, and that dispatch can be what completes the
   delivery.

   This is the case of commit f305ca916ad2 ("Cygwin: signal: Prevent
   unexpected crash on frequent SIGSEGV").  With Cygwin 3.6.2 the first
   signal is not delivered, and the process can die.

   The scenario runs in a child process forked from the parent, so the
   parent reads the real wait status of the child.  Exit status 0 is a
   pass, 1 a failure.  */

#define _WIN32_WINNT 0x0600
#include <windows.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>

#define SIGNALS 50

extern char fault_insn[];

static char *page;
static volatile LONG handled;
static volatile int target_ready;
static volatile int done;

static void
usr1_handler (int sig)
{
  (void) sig;
  ++handled;
}

static LONG CALLBACK
early_veh (EXCEPTION_POINTERS *ep)
{
  if (ep->ExceptionRecord->ExceptionCode != (DWORD) STATUS_ACCESS_VIOLATION
      || ep->ContextRecord->Rip != (DWORD64) fault_insn)
    return EXCEPTION_CONTINUE_SEARCH;
  ep->ContextRecord->Rip += 2;		/* length of the movb */
  return EXCEPTION_CONTINUE_EXECUTION;
}

/* Read the inaccessible page until told to stop. */
static void * __attribute__ ((noinline, noclone))
target (void *arg)
{
  (void) arg;
  target_ready = 1;
  __asm__ volatile (".globl fault_insn\n"
		    "fault_insn:\n"
		    "\tmovb (%%rcx), %%al\n"
		    "\tcmpl $0, %1\n"
		    "\tje fault_insn\n"
		    : : "c" (page), "m" (done) : "rax", "cc", "memory");
  return NULL;
}

static int
child (void)
{
  struct sigaction sa;
  pthread_t t;
  int n, i;

  memset (&sa, 0, sizeof sa);
  sa.sa_handler = usr1_handler;
  if (sigaction (SIGUSR1, &sa, NULL) < 0)
    return 2;
  page = VirtualAlloc (NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_NOACCESS);
  if (!page || !AddVectoredExceptionHandler (1, early_veh))
    return 2;
  if (pthread_create (&t, NULL, target, NULL) != 0)
    return 2;
  while (!target_ready)
    usleep (1);

  for (n = 0; n < SIGNALS; ++n)
    {
      pthread_kill (t, SIGUSR1);
      for (i = 0; handled == n && i < 2000; ++i)
	usleep (1000);
      if (handled == n)
	{
	  printf ("signal %d of %d not delivered\n", n + 1, SIGNALS);
	  return 1;
	}
    }
  done = 1;
  pthread_join (t, NULL);
  return 0;
}

static int
parent (pid_t pid)
{
  int st, i;

  /* Bounded, so that a failure cannot hang the test run. */
  for (i = 0; i < 800 && waitpid (pid, &st, WNOHANG) != pid; ++i)
    usleep (10000);
  if (i == 800)
    {
      kill (pid, SIGKILL);
      waitpid (pid, &st, 0);
    }

  if (WIFEXITED (st) && WEXITSTATUS (st) == 0)
    {
      printf ("PASS: %d signals delivered to a faulting thread\n", SIGNALS);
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
