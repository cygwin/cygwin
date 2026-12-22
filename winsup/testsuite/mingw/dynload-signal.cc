/* dynload-signal.cc

   This file is part of Cygwin.

   This software is a copyrighted work licensed under the terms of the
   Cygwin license.  Please consult the file "CYGWIN_LICENSE" for details.

   Check that a program which loads the Cygwin DLL dynamically can use a
   call that needs the signal thread, sigpending(), without waiting
   alertably.

   This program is built with MinGW and loads the DLL by itself, like
   cygload.  The DLL path is its only argument.  The child process loads
   the DLL with LoadLibrary, calls cygwin_dll_init and then sigpending(),
   and never waits alertably.  It runs in a child process because the
   call blocks when the signal thread was not started, and
   because cygrun turns some exit codes into 0, which automake counts as
   a pass.  The parent process never loads the DLL.  It reads the real exit
   code of the child and passes it on.  It fails the test when the child
   has not finished after 10 seconds. */

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void (*init_fn) (void);
typedef int (*sigpending_fn) (void *);

/* Cygwin puts its TLS at the top of the stack of the thread that loads the
   DLL, and needs __CYGTLS_PADSIZE__ (12800) bytes there.  Reserve more than
   that before the CRT startup code runs, so that the TLS does not overwrite
   what the CRT keeps at the top of the stack.  The CRT calls exit() after
   main(), so this function never returns and the bytes the TLS overwrites
   are not needed again: nothing is backed up or restored.  */
extern "C" int mainCRTStartup ();

extern "C" int __stdcall
dynload_signal_CRTStartup ()
{
  volatile char padding[32768];

  padding[0] = 0;
  int ret = mainCRTStartup ();
  padding[sizeof padding - 1] = 0;	/* keep the array alive */
  return ret;
}

static int
child (const char *dll)
{
  HMODULE h = LoadLibraryA (dll);
  if (!h)
    {
      fprintf (stderr, "LoadLibrary (%s) failed: %lu\n", dll, GetLastError ());
      return 2;
    }

  init_fn dll_init = reinterpret_cast<init_fn>
    (reinterpret_cast<void *> (GetProcAddress (h, "cygwin_dll_init")));
  if (!dll_init)
    {
      fprintf (stderr, "cannot find cygwin_dll_init\n");
      return 2;
    }

  sigpending_fn dll_sigpending = reinterpret_cast<sigpending_fn>
    (reinterpret_cast<void *> (GetProcAddress (h, "sigpending")));
  if (!dll_sigpending)
    {
      fprintf (stderr, "cannot find sigpending\n");
      return 2;
    }

  dll_init ();

  char set[16];
  memset (set, 0, sizeof set);
  int ret = dll_sigpending (set);
  if (ret != 0)
    {
      fprintf (stderr, "sigpending returned %d\n", ret);
      return 1;
    }

  exit (0);
}

static int
parent (const char *dll)
{
  char exe[MAX_PATH];
  char cmd[2 * MAX_PATH + 32];

  if (!GetModuleFileNameA (NULL, exe, sizeof exe))
    {
      fprintf (stderr, "GetModuleFileName failed: %lu\n", GetLastError ());
      return 1;
    }
  snprintf (cmd, sizeof cmd, "\"%s\" child \"%s\"", exe, dll);

  STARTUPINFOA si;
  PROCESS_INFORMATION pi;
  memset (&si, 0, sizeof si);
  si.cb = sizeof si;
  if (!CreateProcessA (exe, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi))
    {
      fprintf (stderr, "CreateProcess failed: %lu\n", GetLastError ());
      return 1;
    }

  if (WaitForSingleObject (pi.hProcess, 10000) != WAIT_OBJECT_0)
    {
      fprintf (stderr, "FAIL: sigpending() did not return: "
		       "the signal thread was not started\n");
      TerminateProcess (pi.hProcess, 1);
      CloseHandle (pi.hProcess);
      CloseHandle (pi.hThread);
      return 1;
    }

  DWORD ec = 1;
  GetExitCodeProcess (pi.hProcess, &ec);
  CloseHandle (pi.hProcess);
  CloseHandle (pi.hThread);

  if (ec == 0)
    return 0;
  fprintf (stderr, "FAIL: child exit code 0x%lx\n", (unsigned long) ec);
  return 1;
}

int
main (int argc, char **argv)
{
  if (argc >= 3 && strcmp (argv[1], "child") == 0)
    return child (argv[2]);
  return parent (argc >= 2 ? argv[1] : "cygwin1.dll");
}
