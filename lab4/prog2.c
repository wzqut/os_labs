#include "common.h"
#include <dlfcn.h>

static const char *paths[] = {"./libimpl1.so", "./libimpl2.so"};

typedef struct {
    void *handle;
    integral_func *integral;
    gcd_func *divisor;
} Library;

static int load_library(Library *lib, int index)
{
    Library next = {0};
    next.handle = dlopen(paths[index], RTLD_LOCAL | RTLD_NOW);
    if (!next.handle) {
        fprintf(stderr, "dlopen: %s\n", dlerror());
        return 0;
    }

    dlerror();
    next.integral = (integral_func *)dlsym(next.handle, "sin_integral");
    const char *error = dlerror();
    if (error || !next.integral) {
        fprintf(stderr, "dlsym sin_integral: %s\n", error ? error : "NULL");
        dlclose(next.handle);
        return 0;
    }

    dlerror();
    next.divisor = (gcd_func *)dlsym(next.handle, "gcd");
    error = dlerror();
    if (error || !next.divisor) {
        fprintf(stderr, "dlsym gcd: %s\n", error ? error : "NULL");
        dlclose(next.handle);
        return 0;
    }

    /* Keep the old implementation usable if loading the new one fails. */
    if (lib->handle) dlclose(lib->handle);
    *lib = next;
    return 1;
}

int main(void)
{
    Library lib = {0};
    int current = 0;
    if (!load_library(&lib, current)) return EXIT_FAILURE;

    puts("Program 2: runtime loading");
    puts("Implementation 1");
    puts("0 | 1 a b e | 2 a b | EOF to exit");
    char line[256];
    while (read_command(line, sizeof(line))) {
        if (execute_command(line, lib.integral, lib.divisor)) {
            int next = 1 - current;
            if (load_library(&lib, next)) {
                current = next;
                printf("Implementation %d\n", current + 1);
            } else {
                fprintf(stderr, "Previous implementation remains active\n");
            }
        }
    }
    dlclose(lib.handle);
    return 0;
}
