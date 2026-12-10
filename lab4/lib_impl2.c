#include "contracts.h"
#include <math.h>

/* Trapezoids. The last trapezoid may be shorter than e. */
float sin_integral(float a, float b, float e)
{
    if (!isfinite(a) || !isfinite(b) || !isfinite(e) || e <= 0)
        return NAN;

    double left = a, right = b, sign = 1.0;
    if (left > right) {
        double tmp = left;
        left = right;
        right = tmp;
        sign = -1.0;
    }

    double sum = 0.0;
    for (double x = left; x < right; ) {
        double next = fmin(x + e, right);
        if (next <= x) return NAN;
        sum += (sin(x) + sin(next)) * (next - x) / 2.0;
        x = next;
    }
    return (float)(sign * sum);
}

/* Naive search: first common divisor from min(a,b) downwards. */
int gcd(int a, int b)
{
    if (a <= 0 || b <= 0) return -1;
    for (int d = a < b ? a : b; d >= 1; --d) {
        if (a % d == 0 && b % d == 0)
            return d;
    }
    return 1;
}
