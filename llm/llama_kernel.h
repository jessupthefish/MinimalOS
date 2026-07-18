#ifndef LLAMA_KERNEL_H
#define LLAMA_KERNEL_H

void llama_init(void);
int llama_load_model(const char* checkpoint_path);
void llama_generate(const char* prompt, int max_tokens);
int get_model_vocab_size(void);

#endif
