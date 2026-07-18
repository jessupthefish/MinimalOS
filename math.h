#ifndef MATH_H
#define MATH_H

static inline float sqrtf(float x) {
    if (x <= 0.0f) return 0.0f;
    
    float guess = x;
    for (int i = 0; i < 10; i++) {
        guess = (guess + x / guess) * 0.5f;
    }
    return guess;
}

static inline float expf(float x) {
    if (x > 88.0f)  return 3.4e38f;
    if (x < -88.0f) return 0.0f;

    //Range reduction: halve x until |x| < 0.5, then square result back up
    int k = 0;
    while (x > 0.5f || x < -0.5f) { x *= 0.5f; k++; }

    //Taylor series — converges fast for small x
    float result = 1.0f + x;
    float term = x;
    for (int i = 2; i < 8; i++) {
        term *= x / i;
        result += term;
    }

    //Square back up: exp(x) = exp(x/2)^2, applied k times
    while (k--) result *= result;
    return result;
}

// Only exact integer exponents (positive or negative) are supported — there's
// no logf() in this freestanding math library, so fractional exponents can't
// be computed via expf(exp * logf(base)). Currently unused in this codebase;
// implement logf and switch to that if a fractional exponent is ever needed.
static inline float powf(float base, float exp) {
    if (exp == 0.0f) return 1.0f;
    if (exp == 1.0f) return base;

    int exp_int = (int)exp;
    int negative = exp_int < 0;
    if (negative) exp_int = -exp_int;

    float result = 1.0f;
    for (int i = 0; i < exp_int; i++) {
        result *= base;
    }

    return negative ? (1.0f / result) : result;
}

static inline float fabsf(float x) {
    return (x < 0.0f) ? -x : x;
}

#endif
