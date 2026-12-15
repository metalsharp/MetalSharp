#ifndef METALSHARP_BACKEND_SUBPROCESS_H
#define METALSHARP_BACKEND_SUBPROCESS_H
#include <stdio.h>
/* popen() for reading a command's output. The backend forks workers that go on without exec while its other threads
 * run commands: a fork in the middle of popen() would leave the worker's copy of libc's popen lock taken for good, so
 * none happens during this one. Close it with pclose(). */
FILE* ms_popen(const char* command);
/* For such a worker, right after the fork: lets go of every descriptor above stderr it inherited (the backend's
 * sockets stay bound otherwise). */
void ms_drop_inherited_descriptors(void);
#endif
