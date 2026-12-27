/* android wrapper shim for openat2.
   Copyright (C) 2026 Free Software Foundation, Inc.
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

/* New in glibc 2.43, so upstream fakechroot has no body for it to include.  */

#include <config.h>
#include "android/wrapper.h"

#include <fcntl.h>

wrapper(openat2, int, (int dirfd, const char * path,
                       const struct open_how * how, size_t usize))
{
    char fakechroot_buf[FAKECHROOT_PATH_MAX];
    int fd;

    debug("openat2(%d, \"%s\", &how, %zd)", dirfd, path, usize);

    /* A relative PATH stays as it is: DIRFD and the current directory are real,
       and most of the RESOLVE_ flags are about how it is written.  With
       RESOLVE_IN_ROOT, / is DIRFD and not our root.  */
    if (path != NULL && *path == '/' && how != NULL
        && !(how->resolve & RESOLVE_IN_ROOT)) {
        path = android_self_exe(path, fakechroot_buf)
               ? fakechroot_buf : expand_chroot_rel_path(path, fakechroot_buf);
        if (path == NULL) {
            return -1;
        }
    }

    fd = nextcall(openat2)(dirfd, path, how, usize);

    /* Android does not let apps make this call.  Without RESOLVE_ flags openat
       does the same; what asks for them has to cope, as on an older kernel.  */
    if (fd == -1 && errno == ENOSYS && how != NULL
        && usize >= sizeof(*how) && how->resolve == 0) {
        fd = __openat64(dirfd, path, how->flags, (mode_t) how->mode);
    }
    return fd;
}

extern __typeof (__fc_openat2) __fc_openat2;
