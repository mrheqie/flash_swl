/**
 * Minimal syscalls for newlib-nano — stubs, no semihosting.
 */
#include <sys/stat.h>
#include <sys/types.h>
#include <errno.h>
#include <unistd.h>

extern char _ebss;

caddr_t _sbrk(int incr)
{
    static char *heap_ptr = 0;
    if (heap_ptr == 0) heap_ptr = &_ebss;
    char *prev = heap_ptr;
    heap_ptr += incr;
    return (caddr_t)prev;
}

int _write(int fd, const char *ptr, int len)
{
    (void)fd; (void)ptr;
    return len;
}

int _read(int fd, char *ptr, int len)
{
    (void)fd; (void)ptr; (void)len;
    return 0;
}

int _close(int fd) { (void)fd; return 0; }
int _fstat(int fd, struct stat *st) { (void)fd; st->st_mode = S_IFCHR; return 0; }
int _isatty(int fd) { return (fd <= 2); }
int _lseek(int fd, int ptr, int dir) { (void)fd; (void)ptr; (void)dir; return 0; }

void _exit(int status)
{
    (void)status;
    while (1) { __asm__("wfi"); }
}

int _kill(int pid, int sig) { (void)pid; (void)sig; errno = EINVAL; return -1; }
int _getpid(void) { return 1; }
