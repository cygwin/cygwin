/* singlestep-unload.cc

   This file is part of Cygwin.

   This software is a copyrighted work licensed under the terms of the
   Cygwin license.  Please consult the file "CYGWIN_LICENSE" for
   details.

   Test that the vectored exception handler installed on first signal
   delivery is removed when a dynamically loaded cygwin1.dll is unloaded
   with FreeLibrary().  No Cygwin test hooks are needed.

   This is a MinGW program like cygload.cc.  The child loads cygwin1.dll
   with LoadLibrary(), initializes it with cygwin_dll_init() and triggers a
   real signal delivery, which registers Cygwin's permanent VEH.  After
   FreeLibrary() it throws a C++ exception.  On x86_64 that enters the
   Windows exception dispatcher through RaiseException(), which calls every
   registered vectored exception handler.  If the handler was not removed,
   it points into the unloaded DLL and the child crashes with an access
   violation.  Otherwise the exception is caught and the child exits with
   status 0.

   Usage: singlestep-unload [-cygwin cygwin1.dll]
   The parent forks a child process (by CreateProcess) so the parent can
   report a crash of the child as a test failure.  Exit status 0 is a pass,
   1 a failure, 2 a setup error.  */

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void (*init_fn) (void);
typedef void (*sighandler_t) (int);
typedef int (*signal_fn) (int, sighandler_t);
typedef int (*pthread_create_fn) (void **, const void *, void * (*) (void *),
				  void *);
typedef int (*pthread_join_fn) (void *, void **);
typedef int (*pthread_kill_fn) (void *, int);

static volatile int delivered;
static volatile int target_ready;

static void
usr1_handler (int sig)
{
  (void) sig;
  delivered = 1;
}

static void *
target (void *arg)
{
  (void) arg;
  target_ready = 1;
  while (!delivered)
    ;				/* pure user code, no Cygwin calls */
  return NULL;
}

extern "C" int mainCRTStartup ();

/* cygwin_dll_init() sets up _cygtls at the top of the stack.  Reserve 32K
   in the entry point's frame so that cygtls lands in this padding and not
   in the frames of main() and its callees.  mainCRTStartup() exits the
   process, so we do not return through this frame.  */
extern "C" int __stdcall
singlestep_unload_CRTStartup ()
{
  volatile char padding[32768];
  padding[0] = 0;
  int ret = mainCRTStartup ();
  padding[sizeof padding - 1] = 0;
  return ret;
}

static void __attribute__ ((noinline))
do_throw ()
{
  throw 1;
}

static int
child (const char *dll)
{
  HMODULE h = LoadLibraryA (dll);
  if (!h)
    {
      fprintf (stderr, "LoadLibrary (%s) failed: %lu\n", dll,
	       (unsigned long) GetLastError ());
      return 2;
    }

  init_fn dll_init = (init_fn) (void *) GetProcAddress (h, "cygwin_dll_init");
  if (!dll_init)
    {
      fprintf (stderr, "cannot find cygwin_dll_init\n");
      return 2;
    }
  dll_init ();

  signal_fn sig_func = (signal_fn) (void *) GetProcAddress (h, "signal");
  pthread_create_fn pc =
    (pthread_create_fn) (void *) GetProcAddress (h, "pthread_create");
  pthread_join_fn pj =
    (pthread_join_fn) (void *) GetProcAddress (h, "pthread_join");
  pthread_kill_fn pk =
    (pthread_kill_fn) (void *) GetProcAddress (h, "pthread_kill");
  if (!sig_func || !pc || !pj || !pk)
    {
      fprintf (stderr, "missing cygwin exports\n");
      return 2;
    }

  sig_func (30 /* Cygwin SIGUSR1 */, usr1_handler);

  void *t = NULL;
  if (pc (&t, NULL, target, NULL) != 0)
    {
      fprintf (stderr, "pthread_create failed\n");
      return 2;
    }
  while (!target_ready)
    Sleep (1);
  Sleep (50);

  if (pk (t, 30) != 0)
    {
      fprintf (stderr, "pthread_kill failed\n");
      return 2;
    }

  ULONGLONG start = GetTickCount64 ();
  while (!delivered)
    {
      if (GetTickCount64 () - start > 5000)
	{
	  fprintf (stderr, "signal not delivered\n");
	  return 3;
	}
      Sleep (1);
    }
  pj (t, NULL);

  Sleep (200); /* let cygwin threads park in kernel waits */
  if (!FreeLibrary (h))
    {
      fprintf (stderr, "FreeLibrary failed: %lu\n",
	       (unsigned long) GetLastError ());
      return 3;
    }

  const char *base = strrchr (dll, '\\');
  if (!base)
    base = strrchr (dll, '/');
  base = base ? base + 1 : dll;
  if (GetModuleHandleA (base))
    {
      fprintf (stderr, "DLL still loaded after FreeLibrary\n");
      return 3;
    }

  /* On x86_64 a C++ throw goes through RaiseException() and hence calls
     every registered vectored exception handler.  A handler left in the
     unmapped DLL crashes here. */
  try
    {
      do_throw ();
    }
  catch (int)
    {
    }

  return 0;
}

static int
parent (const char *self, const char *dll)
{
  char cmd[2 * MAX_PATH + 32];
  snprintf (cmd, sizeof cmd, "\"%s\" child \"%s\"", self, dll);

  STARTUPINFOA si;
  PROCESS_INFORMATION pi;
  memset (&si, 0, sizeof si);
  si.cb = sizeof si;
  memset (&pi, 0, sizeof pi);
  if (!CreateProcessA (NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi))
    {
      fprintf (stderr, "CreateProcess failed: %lu\n",
	       (unsigned long) GetLastError ());
      return 2;
    }
  CloseHandle (pi.hThread);

  if (WaitForSingleObject (pi.hProcess, 30000) != WAIT_OBJECT_0)
    {
      TerminateProcess (pi.hProcess, 1);
      CloseHandle (pi.hProcess);
      fprintf (stderr, "child did not finish\n");
      return 1;
    }
  DWORD code = 1;
  GetExitCodeProcess (pi.hProcess, &code);
  CloseHandle (pi.hProcess);

  if (code == 0)
    {
      printf ("PASS: dynamically loaded DLL unloaded cleanly after"
	      " signal delivery\n");
      return 0;
    }
  printf ("FAIL: child exit code 0x%lx\n", (unsigned long) code);
  return 1;
}

int
main (int argc, char **argv)
{
  if (argc >= 3 && strcmp (argv[1], "child") == 0)
    return child (argv[2]);

  char self[MAX_PATH];
  if (!GetModuleFileNameA (NULL, self, sizeof self))
    return 2;

  if (argc == 3 && strcmp (argv[1], "-cygwin") == 0)
    return parent (self, argv[2]);
  if (argc != 1)
    {
      fprintf (stderr, "Usage: %s [-cygwin cygwin1.dll]\n", argv[0]);
      return 2;
    }

  /* Default: cygwin1.dll found in the PATH first. */
  return parent (self, "cygwin1.dll");
}
