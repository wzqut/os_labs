#ifndef CONTRACTS_H
#define CONTRACTS_H

float sin_integral(float a, float b, float e);
int gcd(int a, int b);

typedef float integral_func(float, float, float);
typedef int gcd_func(int, int);

#endif
