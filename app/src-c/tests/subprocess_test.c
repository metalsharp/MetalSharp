/* Workers forked without exec, as setup's is, while another thread runs commands all the time: each can run its own,
 * and none of them keeps the descriptors it inherited. */
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#include "metalsharp_backend/subprocess.h"
#include <assert.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

static atomic_bool stop;

static void* run_commands(void* argument) {
    (void)argument;
    while (!atomic_load(&stop)) {
        char line[16];
        FILE* pipe = ms_popen("sleep 0.01; echo parent");
        assert(pipe);
        assert(fgets(line, sizeof(line), pipe) && !strcmp(line, "parent\n"));
        assert(pclose(pipe) == 0);
    }
    return NULL;
}

int main(void) {
    pthread_t thread;
    int sockets[2];
    char byte;
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
    assert(pthread_create(&thread, NULL, run_commands, NULL) == 0);
    for (int i = 0; i < 100; i++) {
        int status;
        pid_t worker;
        usleep((useconds_t)(i * 137 % 5000));
        worker = fork();
        assert(worker >= 0);
        if (worker == 0) {
            char line[16] = "";
            FILE* pipe;
            alarm(20); /* a worker that hangs fails */
            ms_drop_inherited_descriptors();
            if (i == 0)
                (void)!write(sockets[1], "x", 1); /* goes to /dev/null */
            for (int run = 0; run < 2; run++) {
                if (!(pipe = ms_popen("echo worker")))
                    _exit(1);
                if (!fgets(line, sizeof(line), pipe) || strcmp(line, "worker\n"))
                    _exit(2);
                if (pclose(pipe) != 0)
                    _exit(3);
            }
            _exit(0);
        }
        assert(waitpid(worker, &status, 0) == worker);
        assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    }
    assert(recv(sockets[0], &byte, 1, MSG_DONTWAIT) < 0);
    atomic_store(&stop, true);
    assert(pthread_join(thread, NULL) == 0);
    puts("subprocess tests passed");
    return 0;
}
