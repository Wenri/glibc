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

#ifndef ANDROID_SELFEXE_H
#define ANDROID_SELFEXE_H 1

#include <stdbool.h>

/* If PATH is the link to what this process runs and the kernel would say the
   loader, store the path of the program in BUF, which has FAKECHROOT_PATH_MAX
   bytes, and return true.  Keeps errno.  */
bool android_self_exe (const char *path, char *buf) attribute_hidden;

#endif
