#ifndef LLAMA_KERNEL_H
#define LLAMA_KERNEL_H

#include <stdint.h>

void llama_init(void);
int llama_load_model(const char* checkpoint_path);

// Reseeds the sampler's PRNG. Callers (kernel/shell.c) pass something like
// the current tick count so repeated generations don't produce identical
// output - llm/ deliberately has no dependency on kernel/timer.h, so it
// can't read the clock itself.
void llama_set_seed(uint32_t seed);

// temperature <= 0.0f means greedy argmax (deterministic, the original
// behavior). temperature > 0.0f scales the logits and samples from the
// resulting softmax distribution using the seeded PRNG.
void llama_generate(const char* prompt, int max_tokens, float temperature);

int get_model_vocab_size(void);

#endif
