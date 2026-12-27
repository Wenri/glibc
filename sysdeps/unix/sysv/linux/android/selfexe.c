/* /proc/self/exe for a program that the loader was asked to run.
   This file is part of the GNU C Library.

   The GNU C Library is free software; you can redistribute it and/or
   modify it under the terms of the GNU Lesser General Public
   License as published by the Free Software Foundation; either
   version 2.1 of the License, or (at your option) any later version.

   The GNU C Library is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
   Lesser General Public License for more details.

   You should have received a copy of the GNU Lesser General Public
   License along with the GNU C Library; if not, see
   <https://www.gnu.org/licenses/>.  */

/* A program whose PT_INTERP is not the loader of this libc is run as
   `ld.so --argv0 NAME PROGRAM ...' (execve.c), and to the kernel the process
   then runs ld.so.  Programs read /proc/self/exe to find the files that came
   with them or to start themselves again, and got the loader.

   This was selfexe.so, an --preload that replaced readlink and realpath.  In
   here the functions that open or run a file can use it as well, which that
   could not reach.  Not covered are programs that make the system call
   themselves, stat and lstat (the link is still a link), and /proc/PID/exe of
   other processes.  */

#include <config.h>

#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <_itoa.h>
#include <ldsodefs.h>
#include <not-cancel.h>
#include <sys/auxv.h>

#include "wrapper.h"
#include "open.h"
#include "readlink.h"
#include "selfexe.h"

#ifdef SHARED

static bool
names_self_exe (const char *path)
{
  if (path == NULL || strncmp (path, "/proc/", 6) != 0)
    return false;
  path += 6;
  if (strcmp (path, "self/exe") == 0 || strcmp (path, "thread-self/exe") == 0)
    return true;

  unsigned long int pid = 0;
  for (int i = 0; i < 10 && *path >= '0' && *path <= '9'; ++i)
    pid = pid * 10 + (*path++ - '0');
  return pid != 0 && strcmp (path, "/exe") == 0 && pid == __getpid ();
}

bool
android_self_exe (const char *path, char *buf)
{
  /* The kernel tells a program where it mapped the loader.  A loader that was
     run by itself has none, so this is 0 exactly when the link is wrong.  */
  if (!names_self_exe (path) || __getauxval (AT_BASE) != 0)
    return false;

  /* rtld put the program there in place of itself.  A relative name was
     relative to the directory at the start, which l_origin remembers.  */
  const char *program = (const char *) __getauxval (AT_EXECFN);
  if (program == NULL || *program == '\0')
    return false;
  const char *dir = "";
  if (*program != '/')
    {
      const char *slash = strrchr (program, '/');
      if (slash != NULL)
	program = slash + 1;
      dir = GL (dl_ns)[LM_ID_BASE]._ns_loaded->l_origin;
      if (dir == NULL || dir == (const char *) -1)
	return false;
    }
  size_t dirlen = strlen (dir);
  if (dirlen + 1 + strlen (program) >= FAKECHROOT_PATH_MAX)
    return false;
  char *end = __mempcpy (buf, dir, dirlen);
  if (dirlen > 0 && end[-1] != '/')
    *end++ = '/';
  strcpy (end, program);

  /* Let the kernel name the file: that is what the link would have said, with
     the links on the way resolved.  Without an answer, e.g. because the file
     was replaced since, the name it was started by has to do.  */
  int saved_errno = errno;
  int fd = nextcall (open) (buf, O_PATH | O_CLOEXEC);
  if (fd >= 0)
    {
      char number[3 * sizeof (int) + 1];
      char link[sizeof "/proc/self/fd/" + sizeof number];
      number[sizeof number - 1] = '\0';
      __stpcpy (__stpcpy (link, "/proc/self/fd/"),
		_itoa_word (fd, number + sizeof number - 1, 10, 0));
      ssize_t len = nextcall (readlink) (link, buf, FAKECHROOT_PATH_MAX - 1);
      if (len > 0)
	buf[len] = '\0';
      __close_nocancel (fd);
    }
  __set_errno (saved_errno);
  return true;
}

#else

/* A static program is what the kernel says it is.  */
bool
android_self_exe (const char *path, char *buf)
{
  return false;
}

#endif
