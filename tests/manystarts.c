// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Preloaded into a program by test-isolation.sh: runs its main() once for each
// start listed in the file $KREMA_TEST_STARTS, in a forked child of its own.
// The program is loaded once: resolving its 140 or so libraries takes far longer
// than what is tested, that main() refuses to run.
//
// A start is a line of tab-separated fields: the argument, or "-" for none,
// then changes of the environment, NAME=value or only NAME to unset it. Output
// and exit status of start <n>, from 1, go to $KREMA_TEST_STARTS.<n> and
// $KREMA_TEST_STARTS.<n>.status.

#define _GNU_SOURCE

#include <dlfcn.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

typedef int (*Main)(int, char **, char **);

static Main programMain;

static void redirect(int fd, const char *path, int flags)
{
    const int file = open(path, flags, 0600);
    if (file < 0 || dup2(file, fd) < 0) {
        _exit(125);
    }
    close(file);
}

static void start(int argc, char **argv, char *line, const char *output)
{
    alarm(20); // a program that did not refuse may never end
    redirect(STDIN_FILENO, "/dev/null", O_RDONLY);
    redirect(STDOUT_FILENO, output, O_WRONLY | O_CREAT | O_TRUNC);
    dup2(STDOUT_FILENO, STDERR_FILENO);

    char *argument = strsep(&line, "\t");
    char *change;
    while ((change = strsep(&line, "\t"))) {
        char *value = strchr(change, '=');
        if (value) {
            *value++ = '\0';
            setenv(change, value, 1);
        } else {
            unsetenv(change);
        }
    }
    char **arguments = calloc(argc + 2, sizeof(char *));
    memcpy(arguments, argv, argc * sizeof(char *));
    if (strcmp(argument, "-") != 0) {
        arguments[argc++] = argument;
    }
    exit(programMain(argc, arguments, environ));
}

static int runStarts(int argc, char **argv, char **environment)
{
    (void)environment;
    char list[PATH_MAX];
    snprintf(list, sizeof(list), "%s", getenv("KREMA_TEST_STARTS"));
    // Not for what the program starts itself.
    unsetenv("KREMA_TEST_STARTS");
    unsetenv("LD_PRELOAD");

    // All at once: a child that exits would move the position in an open file.
    FILE *file = fopen(list, "re");
    char *starts = NULL;
    size_t size = 0;
    if (!file || getdelim(&starts, &size, '\0', file) < 0) {
        return 125;
    }
    fclose(file);
    char *line;
    for (int n = 1; (line = strsep(&starts, "\n")) && *line; ++n) {
        char output[PATH_MAX + 32];
        snprintf(output, sizeof(output), "%s.%d", list, n);
        const pid_t child = fork();
        if (child == 0) {
            start(argc, argv, line, output);
        }
        int status = 0;
        if (child < 0 || waitpid(child, &status, 0) != child) {
            return 125;
        }
        strcat(output, ".status");
        FILE *result = fopen(output, "we");
        if (!result) {
            return 125;
        }
        fprintf(result, "%d\n", WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status));
        fclose(result);
    }
    return 0;
}

// The C library calls it with the program's main(), once the libraries are
// loaded and initialized.
__attribute__((visibility("default"))) int
__libc_start_main(Main main, int argc, char **argv, void (*init)(void), void (*fini)(void), void (*rtldFini)(void), void *stackEnd)
{
    typedef int (*StartMain)(Main, int, char **, void (*)(void), void (*)(void), void (*)(void), void *);
    const StartMain startMain = (StartMain)dlsym(RTLD_NEXT, "__libc_start_main");
    programMain = main;
    return startMain(getenv("KREMA_TEST_STARTS") ? runStarts : main, argc, argv, init, fini, rtldFini, stackEnd);
}
