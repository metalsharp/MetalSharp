#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#include "metalsharp_backend/subprocess.h"
#include <fcntl.h>
#include <pthread.h>
#include <unistd.h>

static pthread_mutex_t popen_lock = PTHREAD_MUTEX_INITIALIZER;

static void lock_popen(void) {
    (void)pthread_mutex_lock(&popen_lock);
}

static void unlock_popen(void) {
    (void)pthread_mutex_unlock(&popen_lock);
}

/* Before main: a fork while another thread registered them would not be covered. */
__attribute__((constructor)) static void register_fork_handlers(void) {
    (void)pthread_atfork(lock_popen, unlock_popen, unlock_popen);
}

FILE* ms_popen(const char* command) {
    FILE* pipe;
    lock_popen();
    pipe = popen(command, "r");
    unlock_popen();
    return pipe;
}

/* They become /dev/null rather than closed. popen() has each command it starts close the pipes of the popen()s still
 * open, and the worker inherits that list from the backend's other threads: with those descriptors closed under it,
 * every command the worker ran failed (exit code 127), and setup found no MetalSharp Wine to install. */
void ms_drop_inherited_descriptors(void) {
    long limit = sysconf(_SC_OPEN_MAX);
    int null = open("/dev/null", O_RDWR | O_CLOEXEC);
    if (limit < 3 || limit > 16384)
        limit = 16384;
    for (int fd = 3; fd < (int)limit; fd++) {
        if (fd == null || fcntl(fd, F_GETFD) == -1)
            continue;
        if (null < 0 || dup2(null, fd) < 0)
            (void)close(fd);
        else
            (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
    }
    if (null > 2)
        (void)close(null);
}
