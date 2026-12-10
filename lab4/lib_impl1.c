#include "contracts.h"
#include <math.h>

/* Left rectangles. The last rectangle may be shorter than e. */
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
        sum += sin(x) * (next - x);
        x = next;
    }
    return (float)(sign * sum);
}

/* Euclidean algorithm. */
int gcd(int a, int b)
{
    if (a <= 0 || b <= 0) return -1;
    while (b != 0) {
        int r = a % b;
        a = b;
        b = r;
    }
    return a;
}
