/* ld.so opens every library with __open64_nocancel but must NOT get the one that
   translates: it does that itself (elf/dl-android-paths.h), and libc_pic.a's would
   bring the whole android layer along, see dl-access.c.  This unit compiles with
   MODULE_NAME=rtld, which leaves the translation out.  */
#include "open64_nocancel.c"
