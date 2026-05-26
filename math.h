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
    float result = 1.0f;
    float term = 1.0f;
    
    for (int i = 1; i < 20; i++) {
        term *= x / i;
        result += term;
        if (term < 0.00001f && term > -0.00001f) break;
    }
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