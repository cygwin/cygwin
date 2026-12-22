# Makefile.am for Cygwin testsuite MINGW executables
#
# This file is part of Cygwin.
#
# This software is a copyrighted work licensed under the terms of the
# Cygwin license.  Please consult the file "CYGWIN_LICENSE" for
# details.

# This makefile requires GNU make.

# These are built with the MinGW compiler, so are in a separate Makefile here
# because it's tricky with Automake to use different compilers for the same
# language in the same Makefile.

override CC = @MINGW_CC@
override CXX = @MINGW_CXX@
AM_CPPFLAGS =

noinst_PROGRAMS = cygrun cygload winchild pty-native-input singlestep-unload dynload-signal unload-continue

cygrun_SOURCES = \
	../cygrun.c

cygload_SOURCES = \
	../winsup.api/cygload.cc
cygload_LDFLAGS=-static -Wl,-e,cygloadCRTStartup -Wl,--disable-high-entropy-va

winchild_SOURCES = \
	../winsup.api/posix_spawn/winchild.c
winchild_LDFLAGS=-municode
winchild_LDADD=-lntdll

pty_native_input_SOURCES = \
	pty-native-input.c

singlestep_unload_SOURCES = \
	singlestep-unload.cc
singlestep_unload_LDFLAGS = -static -Wl,-e,singlestep_unload_CRTStartup -Wl,--disable-high-entropy-va

dynload_signal_SOURCES = \
	dynload-signal.cc
dynload_signal_LDFLAGS = -static -Wl,-e,dynload_signal_CRTStartup -Wl,--disable-high-entropy-va

unload_continue_SOURCES = \
	unload-continue.cc
unload_continue_LDFLAGS = -static -Wl,-e,unload_continue_CRTStartup -Wl,--disable-high-entropy-va
