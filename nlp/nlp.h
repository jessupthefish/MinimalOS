#ifndef NLP_H
#define NLP_H

#define NLP_OUT_SIZE 600

// Tries to translate a natural-language sentence into an existing shell
// command line. Two layers, tried in order:
//  1. Deterministic trigger-phrase patterns (fast, no model needed).
//  2. Embedding similarity against the loaded LLM's real token embeddings
//     (only tried if layer 1 found no match; loads the default model on
//     first use if none is loaded yet).
// Returns 1 and fills `out` (must be at least NLP_OUT_SIZE bytes) with the
// translated command line if either layer matched, 0 otherwise - callers
// should fall back to their own "unknown command" handling on 0.
int nlp_try_translate(const char *input, char *out);

#endif
