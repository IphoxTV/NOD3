/* bench/numerico/rsswrap.c - run a child, report its peak RSS.
 * Usage: rsswrap <cmd> [args...]
 * Child stdout/stderr pass through; on exit prints
 * "RSSWRAP_KB <ru_maxrss>" to stderr and exits with child's code.
 * Exists because wait4 rusage from the (numpy-importing) Python
 * orchestrator inherits the parent's resident peak at fork; from
 * this tiny parent the child's ru_maxrss is its own. */
#define _DEFAULT_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    pid_t pid = fork();
    if (pid == 0) {
        execvp(argv[1], &argv[1]);
        _exit(127);
    }
    int status;
    struct rusage ru;
    if (wait4(pid, &status, 0, &ru) < 0) return 2;
    fprintf(stderr, "RSSWRAP_KB %ld\n", ru.ru_maxrss);
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    return 2;
}
