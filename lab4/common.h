#ifndef COMMON_H
#define COMMON_H

#include "contracts.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <limits.h>
#include <math.h>

static inline int parse_int(const char *s, int *out)
{
    if (!s) return 0;
    char *end;
    errno = 0;
    long n = strtol(s, &end, 10);
    if (errno || end == s || *end || n < INT_MIN || n > INT_MAX)
        return 0;
    *out = (int)n;
    return 1;
}

static inline int parse_float(const char *s, float *out)
{
    if (!s) return 0;
    char *end;
    errno = 0;
    float n = strtof(s, &end);
    if (errno || end == s || *end || !isfinite(n)) return 0;
    *out = n;
    return 1;
}

/* Return 1 for a valid switch command; 0 for all other commands. */
static inline int execute_command(char *line, integral_func *integral,
                                  gcd_func *divisor)
{
    const char *sep = " \t\r\n";
    char *cmd = strtok(line, sep);
    if (!cmd) return 0;

    if (strcmp(cmd, "0") == 0 && !strtok(NULL, sep)) return 1;
    if (strcmp(cmd, "1") == 0) {
        float a, b, e;
        if (parse_float(strtok(NULL, sep), &a) &&
            parse_float(strtok(NULL, sep), &b) &&
            parse_float(strtok(NULL, sep), &e) &&
            !strtok(NULL, sep) && e > 0) {
            float result = integral(a, b, e);
            if (isfinite(result)) printf("%.9g\n", result);
            else fprintf(stderr, "Error: integration failed\n");
            return 0;
        }
        fprintf(stderr, "Expected: 1 a b e (e > 0)\n");
    } else if (strcmp(cmd, "2") == 0) {
        int a, b;
        if (parse_int(strtok(NULL, sep), &a) &&
            parse_int(strtok(NULL, sep), &b) &&
            !strtok(NULL, sep) && a > 0 && b > 0) {
            printf("%d\n", divisor(a, b));
            return 0;
        }
        fprintf(stderr, "Expected: 2 a b (positive integers)\n");
    } else {
        fprintf(stderr, "Unknown or invalid command\n");
    }
    return 0;
}

/* Read one complete command; discard excessively long lines. */
static inline int read_command(char *line, int size)
{
    while (fgets(line, size, stdin)) {
        if (strchr(line, '\n') || feof(stdin)) return 1;
        int c;
        while ((c = getchar()) != '\n' && c != EOF) {}
        fprintf(stderr, "Error: command too long\n");
    }
    return 0;
}

#endif
