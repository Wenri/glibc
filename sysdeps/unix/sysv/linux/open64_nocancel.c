/* Linux open syscall implementation, LFS, non-cancellable.
   Copyright (C) 2018-2026 Free Software Foundation, Inc.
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

#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <stdarg.h>

#include <not-cancel.h>

/* android: what the libc opens for itself comes through here: a stream with a "c"
   in its mode (the time zone, the tables of iconv, setmntent), locales, catalogs,
   utmp and the open action of posix_spawn.  Their names are those of a program,
   its environment or the configuration, so they are names in the root, as they
   are for __open.  ld.so translates its own and has a copy that does not, see
   dl-open64_nocancel.c.  */
#if IS_IN (libc)
# include <config.h>
# include "wrapper.h"
#endif

int
__open64_nocancel (const char *file, int oflag, ...)
{
  int mode = 0;

  if (__OPEN_NEEDS_MODE (oflag))
    {
      va_list arg;
      va_start (arg, oflag);
      mode = va_arg (arg, int);
      va_end (arg);
    }

#if IS_IN (libc)
  char fakechroot_buf[FAKECHROOT_PATH_MAX];

  if (file != NULL
      && (file = expand_chroot_path (file, fakechroot_buf)) == NULL)
    /* Too long to translate; errno is already ENAMETOOLONG.  */
    return -1;
#endif

  return INLINE_SYSCALL_CALL (openat, AT_FDCWD, file, oflag | O_LARGEFILE,
			      mode);
}

hidden_def (__open64_nocancel)

#ifdef __OFF_T_MATCHES_OFF64_T
strong_alias (__open64_nocancel, __open_nocancel)
hidden_def (__open_nocancel)
#endif
