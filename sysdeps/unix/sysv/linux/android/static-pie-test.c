/* A static PIE has to start under our ld.so as it does from the kernel, with the
 * handler for SIGSYS in place (_dl_sigsys_start in dl-sigsys.c).
 *
 * No libc at all, since ours has a handler of its own in libc.a and any other
 * would hide what the start looks like.  aarch64 only.
 *
 *   gcc -O1 -nostdlib -static-pie -fPIE -fno-stack-protector -fno-builtin \
 *       -o static-pie-test static-pie-test.c
 *   A=b <fc>/lib/ld-linux-aarch64.so.1 --argv0 name ./static-pie-test one two
 *
 * Started without ld.so it ends with "Bad system call", as every program does
 * that Android stops at a call and that has no handler.
 */
#include <elf.h>
#include <link.h>

static long
sc (long n, long a, long b, long c, long d)
{
  register long x8 asm ("x8") = n, x0 asm ("x0") = a, x1 asm ("x1") = b;
  register long x2 asm ("x2") = c, x3 asm ("x3") = d;
  asm volatile ("svc 0" : "+r" (x0) : "r" (x8), "r" (x1), "r" (x2), "r" (x3)
		: "memory");
  return x0;
}

static int failed;

static long
len (const char *s)
{
  long n = 0;
  while (s[n] != 0)
    n++;
  return n;
}

static int
same (const char *a, const char *b)
{
  while (*a != 0 && *a == *b)
    a++, b++;
  return *a == *b;
}

static void
check (const char *what, int good)
{
  sc (64, 1, (long) what, len (what), 0);
  if (good)
    sc (64, 1, (long) ": ok\n", 5, 0);
  else
    sc (64, 1, (long) ": FAIL\n", 7, 0);
  failed |= !good;
}

extern ElfW(Dyn) _DYNAMIC[] __attribute__ ((visibility ("hidden")));
extern const ElfW(Ehdr) __ehdr_start __attribute__ ((visibility ("hidden")));
extern void _start (void) __attribute__ ((visibility ("hidden")));
static int bss[20000];

__attribute__ ((used, noreturn)) static void
run (long *sp, long rtld_fini)
{
  long argc = sp[0];
  char **argv = (char **) (sp + 1), **envp = argv + argc + 1;
  ElfW(auxv_t) *av;
  ElfW(Addr) base = (ElfW(Addr)) &__ehdr_start;
  ElfW(Dyn) *dyn;
  int found = 0, pristine = 1, zero = 1;
  char **e;

  check ("arguments", argc == 3 && same (argv[0], "name")
	 && same (argv[1], "one") && same (argv[2], "two") && argv[3] == 0);
  for (e = envp; *e != 0; e++)
    found |= same (*e, "A=b");
  check ("environment", found);
  check ("stack is aligned", ((long) sp & 15) == 0);
  check ("nothing for atexit", rtld_fini == 0);

  found = 0;
  for (av = (ElfW(auxv_t) *) (e + 1); av->a_type != AT_NULL; av++)
    found |= (av->a_type == AT_PHDR && av->a_un.a_val == base + __ehdr_start.e_phoff) << 0
	     | (av->a_type == AT_PHNUM && av->a_un.a_val == __ehdr_start.e_phnum) << 1
	     | (av->a_type == AT_ENTRY && av->a_un.a_val == (ElfW(Addr)) _start) << 2;
  check ("auxiliary vector", found == 7);

  /* The program relocates itself: what ld.so has added would be added twice.  */
  for (dyn = _DYNAMIC; dyn->d_tag != DT_NULL; dyn++)
    if (dyn->d_tag == DT_SYMTAB || dyn->d_tag == DT_STRTAB || dyn->d_tag == DT_RELA)
      pristine &= dyn->d_un.d_ptr < base;
  check ("dynamic section as in the file", pristine);
  for (unsigned int i = 0; i < sizeof (bss) / sizeof (bss[0]); i++)
    zero &= bss[i] == 0;
  check (".bss is zero", zero);

  check ("setgid does nothing", sc (144, 0, 0, 0, 0) == 0);
  check ("set_robust_list is ENOSYS", sc (99, 0, 0, 0, 0) == -38);
  sc (94, failed, 0, 0, 0);
  __builtin_unreachable ();
}

asm (".globl _start\n.hidden _start\n_start:\n\tmov x1, x0\n\tmov x0, sp\n\tb run\n");
