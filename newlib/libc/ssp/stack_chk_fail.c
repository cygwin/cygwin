#include <signal.h>
#include <string.h>
#include <unistd.h>
#include <ssp/ssp.h>

/* Keep this in a separate unit so that it can be overridden in tests.  */

void
__attribute__((__noreturn__))
__stack_chk_fail (void)
{
  char msg[] = "*** stack smashing detected ***: terminated\n";
  write (2, msg, strlen (msg));
  raise (SIGABRT);
  _exit (127);
}
