/* unload-continue.cc

   This file is part of Cygwin.

   This software is a copyrighted work licensed under the terms of the
   Cygwin license.  Please consult the file "CYGWIN_LICENSE" for details.

   Check that a program which loads the Cygwin DLL dynamically and unloads it
   with FreeLibrary can still resume an exception of its own.

   The DLL registers a vectored continue handler when it is attached, and
   that handler must be removed when the DLL is unloaded.  If it is not, it
   keeps pointing into unmapped memory.  Windows calls the
   vectored continue handlers when an exception is resumed with
   EXCEPTION_CONTINUE_EXECUTION, so the first exception the program resumes
   after FreeLibrary crashes it.

   A resumed exception is used on purpose.  An exception that is resolved by
   unwinding, such as a C++ throw, never calls the continue handlers, and
   would not show the problem.

   This program is built with MinGW and loads the DLL by itself, like cygload.
   The DLL path is its only argument.  It runs the test in a child process
   because cygrun turns a crash status such as 0xC0000005 into exit code 0,
   which automake counts as a pass.  The parent process never loads the DLL.
   It reads the real exit code of the child and passes it on.

   There is no skip case: the continue handler is registered unconditionally
   when the DLL is attached.  */

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void (*init_fn) (void);

#define SKIP 77

/* A private customer exception code, with the severity bits set.  */
#define TEST_EXCEPTION 0xE0000001UL

/* Cygwin puts its TLS at the top of the stack of the thread that loads the
   DLL, and needs __CYGTLS_PADSIZE__ (12800) bytes there.  Reserve more than
   that before the CRT startup code runs, so that the TLS does not overwrite
   what the CRT keeps at the top of the stack.  The CRT calls exit() after
   main(), so this function never returns and the bytes the TLS overwrites
   are not needed again: nothing is backed up or restored.  */
extern "C" int mainCRTStartup ();

extern "C" int __stdcall
unload_continue_CRTStartup ()
{
  volatile char padding[32768];

  padding[0] = 0;
  int ret = mainCRTStartup ();
  padding[sizeof padding - 1] = 0;	/* keep the array alive */
  return ret;
}

static LONG WINAPI
test_handler (PEXCEPTION_POINTERS ep)
{
  if (ep->ExceptionRecord->ExceptionCode == TEST_EXCEPTION)
    return EXCEPTION_CONTINUE_EXECUTION;
  return EXCEPTION_CONTINUE_SEARCH;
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

  /* Initialize Cygwin for this thread.  */
  dll_init ();

  /* If the signal thread of the DLL was started, let it go back to its
     kernel wait before its code is unmapped.  */
  Sleep (200);

  if (!FreeLibrary (h))
    {
      fprintf (stderr, "FreeLibrary failed: %lu\n", GetLastError ());
      return 3;
    }

  const char *base = strrchr (dll, '/');
  const char *bs = strrchr (dll, '\\');
  if (bs && (!base || bs > base))
    base = bs;
  base = base ? base + 1 : dll;
  if (GetModuleHandleA (base))
    {
      fprintf (stderr, "DLL still loaded after FreeLibrary\n");
      return 3;
    }

  PVOID veh = AddVectoredExceptionHandler (1, test_handler);
  if (!veh)
    {
      fprintf (stderr, "AddVectoredExceptionHandler failed: %lu\n",
	       GetLastError ());
      return 4;
    }

  /* The handler resumes this exception, so Windows then calls every
     registered vectored continue handler.  One left behind by the DLL
     crashes the process here.  Without it, RaiseException returns.  */
  RaiseException (TEST_EXCEPTION, 0, 0, NULL);

  RemoveVectoredExceptionHandler (veh);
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

  if (WaitForSingleObject (pi.hProcess, 30000) != WAIT_OBJECT_0)
    {
      fprintf (stderr, "child did not finish within 30 seconds\n");
      TerminateProcess (pi.hProcess, 1);
      return 1;
    }

  DWORD ec = 1;
  GetExitCodeProcess (pi.hProcess, &ec);
  CloseHandle (pi.hProcess);
  CloseHandle (pi.hThread);

  if (ec == 0)
    return 0;
  if (ec == SKIP)
    {
      fprintf (stderr, "SKIP: precondition not reached (see child message)\n");
      return SKIP;
    }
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
