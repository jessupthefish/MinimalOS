#ifndef TOKENIZER_H
#define TOKENIZER_H

void tokenizer_init(void);
int tokenizer_load(const char* tokenizer_path, int vocab_size);
void encode(char *text, int *tokens, int *n_tokens);
char* decode(int prev_token, int token);
void tokenizer_free(void);

#endif
