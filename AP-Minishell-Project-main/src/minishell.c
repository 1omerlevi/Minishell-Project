#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pwd.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <signal.h>
#include <limits.h>
#include <stdbool.h>

#define MAX_COMMAND_LENGTH 4096  /* Part 1: max input line length */
#define MAX_ARGS          2048   /* Part 4: max tokens including NULL */
#define MAX_CMDS            64   /* Part 8: max pipeline commands */
#define BRIGHTBLUE "\x1b[34;1m"   /* Part 2: bright blue color */
#define DEFAULT    "\x1b[0m"     /* Part 2: reset color */

volatile sig_atomic_t interrupted = 0; /* Part 6: set when SIGINT received */

void handle_sigint(int sig) {
    (void)sig;
    interrupted = 1;                   /* Part 6: mark interrupted */
    write(STDOUT_FILENO, "\n", 1);     /* Part 6: echo newline */
}

void print_prompt(void) {
    char cwd[PATH_MAX];
    if (getcwd(cwd, sizeof(cwd)) == NULL) {
        fprintf(stderr, "Error: Cannot get current working directory. %s.\n",
                strerror(errno));     /* Part 1: report cwd error */
        exit(EXIT_FAILURE);
    }
    printf("[" BRIGHTBLUE "%s" DEFAULT "]$ ", cwd); /* show prompt */
    fflush(stdout);                              /* flush output */
}

char *resolve_path(const char *input) {
    if (input[0] == '~') {
        struct passwd *pw = getpwuid(getuid());
        if (!pw) {
            fprintf(stderr, "Error: Cannot get passwd entry. %s.\n",
                    strerror(errno));       /* Part 3: home directory lookup */
            return NULL;
        }
        static char path[PATH_MAX];
        snprintf(path, sizeof(path), "%s%s", pw->pw_dir, input + 1); /* build full path */
        return path;
    }
    return (char *)input;                       /* no tilde, return as-is */
}

int split_pipelines(char *input, char **commands) {
    int count = 0;
    char *saveptr, *token = strtok_r(input, "|", &saveptr);
    while (token && count < MAX_CMDS) {
        while (*token == ' ') token++;         /* trim leading spaces */
        commands[count++] = token;             /* record command */
        token = strtok_r(NULL, "|", &saveptr);
    }
    commands[count] = NULL;                    /* NULL-terminate array */
    return count;                              /* return number of commands */
}

int parse_input(char *input, char **args) {
    int i = 0;
    char *p = input;
    while (*p && i < MAX_ARGS - 1) {
        while (*p == ' ' || *p == '\t' || *p == '\n') p++; /* skip whitespace */
        if (*p == '\0') break;
        if (*p == '"') {
            p++;
            args[i++] = p;                     /* start quoted token */
            while (*p && *p != '"') p++;
            // parse_input: return -1 on unmatched quote
            if (*p == '\0') {
                fprintf(stderr, "Error: Malformed command.\n"); /* Part 7: missing quote */
                /* Part 7: signal command-level EXIT_FAILURE by returning <0 */
                return -1; /* main will detect ret < 0 and treat this cd as failing with status 1 */
            }
        
            *p++ = '\0';                       /* terminate token */
        } else {
            args[i++] = p;                     /* start normal token */
            while (*p && *p != ' ' && *p != '\t' && *p != '\n') p++;
            if (*p) *p++ = '\0';              /* terminate token */
        }
    }
    args[i] = NULL;                            /* NULL-terminate args */
    return i;                                  /* return argc */
}

void do_cd(int argc, char **argv) {
    char *target;
    if (argc == 1 || (argc == 2 && strcmp(argv[1], "~") == 0)) {
        target = "~";                         /* go home */
    } else if (argc == 2) { 
        target = argv[1];                     /* Part 3: cd specified */
    } else {
        fprintf(stderr, "Error: Too many arguments to cd.\n"); /* Part 5 */
        return;
    }
    char *path = resolve_path(target);
    if (!path || chdir(path) != 0) {
        fprintf(stderr, "Error: Cannot change directory to '%s'. %s.\n",
                target, strerror(errno));     /* Part 3 & 5: report error */
    }
}

int main(void) {
    struct sigaction sa = {0};
    sa.sa_handler = handle_sigint;        /* install SIGINT handler */
    sigemptyset(&sa.sa_mask);
    sa.sa_flags   = 0;           /* restart syscalls */
    if (sigaction(SIGINT, &sa, NULL) < 0) {
        fprintf(stderr, "Error: Cannot register signal handler. %s.\n",
                strerror(errno)); /* Part 6: handler error */
        exit(EXIT_FAILURE);
    }

    char line[MAX_COMMAND_LENGTH];
    char *commands[MAX_CMDS];
    char *args[MAX_ARGS];

    while (1) {
        interrupted = 0;
        print_prompt();

        if (!fgets(line, sizeof(line), stdin)) {
            if (feof(stdin)) { printf("\n"); break; }
                if (errno == EINTR && interrupted) {
                /* Clear the flag and re-print the prompt */
                continue;
            }
            fprintf(stderr, "Error: Failed to read from stdin. %s.\n",
                    strerror(errno));
            exit(EXIT_FAILURE); 
        }
        if (interrupted) continue;

        int ncmd = split_pipelines(line, commands);
        if (ncmd <= 0) continue;

        /* set up pipes */
        int pipefd[2 * (ncmd - 1)];
        for (int i = 0; i < ncmd - 1; i++) {
            if (pipe(pipefd + 2*i) < 0) {
                fprintf(stderr, "Error: pipe() failed. %s.\n",
                        strerror(errno));
                exit(EXIT_FAILURE);  /* Part 8: pipe error */
            }
        }

        bool skip_wait = false;

        /* Attempt each segment */
        for (int i = 0; i < ncmd; i++) {
            int ret = parse_input(commands[i], args);
            if (ret < 0) {
             /* Part 7: unmatched-quote: this cd returns EXIT_FAILURE (command-level),
                shell remains alive and immediately re-prompts */
                skip_wait   = true;
                break;
            }
            int argc = ret;
            if (argc == 0) continue;

            /* built-in cd */
            if (i == 0 && strcmp(args[0], "cd") == 0) {
                do_cd(argc, args);
                skip_wait   = true;
                break;
            }
            /* built-in exit */
            if (i == 0 && strcmp(args[0], "exit") == 0) {
                exit(EXIT_SUCCESS);
            }

            /* fork/exec */
            pid_t pid = fork();
            if (pid < 0) {
                fprintf(stderr, "Error: fork() failed. %s.\n",
                        strerror(errno));
                skip_wait   = true;
                break;
            }
            if (pid == 0) {
                /* child */
                if (i > 0)           dup2(pipefd[2*(i-1)], STDIN_FILENO);
                if (i < ncmd - 1)    dup2(pipefd[2*i+1], STDOUT_FILENO);
                for (int j = 0; j < 2*(ncmd-1); j++) close(pipefd[j]);
                signal(SIGINT, SIG_DFL);
                execvp(args[0], args);
                fprintf(stderr, "Error: exec() failed. %s.\n",
                        strerror(errno));
                exit(EXIT_FAILURE);
            }
        }

        /* parent cleanup */
        for (int j = 0; j < 2*(ncmd-1); j++) close(pipefd[j]);

        /* wait for children if we didn’t bail early */
        if (!skip_wait) {
            int wstatus;
            for (int i = 0; i < ncmd; i++) {
                pid_t w = wait(&wstatus);
                if (w < 0) {
                    if (errno == EINTR) {
                        // interrupted by SIGINT — retry this wait()
                        i--;       // stay on the same count
                        continue;
                    }
                    if (errno == ECHILD) {
                        break;   // no more children
                    }
                    fprintf(stderr, "Error: wait() failed. %s.\n",
                            strerror(errno));
                    break;
                }
            }
        }

    }

    return EXIT_SUCCESS;
}




