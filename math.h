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

static inline float powf(float base, float exp) {
    if (exp == 0.0f) return 1.0f;
    if (exp == 1.0f) return base;
    
    float result = 1.0f;
    int exp_int = (int)exp;
    
    for (int i = 0; i < exp_int; i++) {
        result *= base;
    }
    
    return result;
}

static inline float fabsf(float x) {
    return (x < 0.0f) ? -x : x;
}

#endif
