#ifndef LLAMA_KERNEL_H
#define LLAMA_KERNEL_H

#include <stdint.h>

void llama_init(void);
int llama_load_model(const char* checkpoint_path);

// Frees the currently loaded model's memory, if any (no-op otherwise).
// llama_load_model() already calls this internally before loading a new
// model - exposed separately so "llm unload" can free memory without
// loading a replacement.
void llama_unload_model(void);

// Returns 1 if a model is currently loaded, 0 otherwise.
int llama_is_loaded(void);

// Exposes the loaded model's token embedding table for nlp/nlp.c's
// embedding-similarity intent matching. Returns NULL/0 if nothing is
// loaded. The table is vocab_size rows of llama_get_embedding_dim()
// floats each, row-major, indexed by token id.
const float* llama_get_embedding_table(void);
int llama_get_embedding_dim(void);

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

// Debug/test hook: forces the next llama_generate() call's first few
// sampled tokens to literally be the tool-use marker's own tokens, so the
// detect-mid-stream/call-a-kernel-function/splice-and-continue mechanism is
// verifiable deterministically without depending on this untuned model
// ever choosing to emit the marker on its own. One-shot (consumed by the
// next call only).
void llama_debug_force_tool_marker(void);

#endif
