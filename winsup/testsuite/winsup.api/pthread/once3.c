/* Test signal delivery after a pthread_once initializer siglongjmps out
   of a signal handler.

   The initializer runs inside Cygwin (incyg == 1).  It does sigsetjmp,
   raises a signal and the handler siglongjmps back, so the code after
   the handler in call_signal_handler never runs.  longjmp must then
   restore the incyg value seen by setjmp; if it clears it instead,
   pthread_once's return path wraps it to 0xffffffff and later signals
   are not delivered while the thread is blocked.  This is the pattern
   of OpenSSL's AArch64 capability probe in a DLL constructor. */

#include "test.h"
#include <poll.h>
#include <setjmp.h>
#include <signal.h>
#include <time.h>

static sigjmp_buf jb;
static volatile sig_atomic_t seen;

static void
jump_handler (int signo)
{
  (void) signo;
  ++seen;
  siglongjmp (jb, 1);
}

static void
handler (int signo)
{
  (void) signo;
  ++seen;
}

static void
initialize (void)
{
  if (sigsetjmp (jb, 1) == 0)
    {
      raise (SIGUSR1);
      assert (0);	/* jump_handler must not return */
    }
}

int
main (void)
{
  struct sigaction action = {0};
  stack_t stack = {0};
  stack.ss_sp = malloc (SIGSTKSZ);
  stack.ss_size = SIGSTKSZ;
  assert (stack.ss_sp != NULL);
  assert (sigaltstack (&stack, NULL) == 0);

  assert (sigemptyset (&action.sa_mask) == 0);

  for (int onstack = 0; onstack < 2; ++onstack)
    {
      pthread_once_t once = PTHREAD_ONCE_INIT;
      action.sa_flags = onstack ? SA_ONSTACK : 0;
      action.sa_handler = jump_handler;
      assert (sigaction (SIGUSR1, &action, NULL) == 0);
      action.sa_handler = handler;
      assert (sigaction (SIGALRM, &action, NULL) == 0);
      seen = 0;
      assert (pthread_once (&once, initialize) == 0);
      assert (seen == 1);

      struct timespec before, after;
      assert (clock_gettime (CLOCK_MONOTONIC, &before) == 0);
      alarm (1);
      assert (poll (NULL, 0, 5000) == -1 && errno == EINTR);
      assert (clock_gettime (CLOCK_MONOTONIC, &after) == 0);
      long elapsed_ms = (after.tv_sec - before.tv_sec) * 1000
			+ (after.tv_nsec - before.tv_nsec) / 1000000;
      assert (elapsed_ms < 4000);
      assert (seen == 2);
    }

  stack.ss_flags = SS_DISABLE;
  assert (sigaltstack (&stack, NULL) == 0);
  free (stack.ss_sp);
  return 0;
}
