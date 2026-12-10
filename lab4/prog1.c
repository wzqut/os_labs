#include "common.h"

int main(void)
{
    char line[256];
    puts("Program 1: linked shared library (implementation 1)");
    puts("1 a b e | 2 a b | EOF to exit");
    while (read_command(line, sizeof(line))) {
        if (execute_command(line, sin_integral, gcd))
            fprintf(stderr, "Switching is only available in program 2\n");
    }
    return 0;
}
