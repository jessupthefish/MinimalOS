#include <stdint.h>
#include <stddef.h>

extern void* malloc(size_t size);
extern void free(void *ptr);
extern void* memcpy(void *dest, const void *src, size_t n);
extern void print_string(const char *str);
extern void print_dec(uint32_t n);

typedef struct {
    uint32_t start_sector;
    uint32_t size;
    uint32_t position;
    int in_use;
} FILE;

extern FILE* fopen(const char *filename, const char *mode);
extern size_t fread(void *ptr, size_t size, size_t nmemb, FILE *stream);
extern int fclose(FILE *stream);

extern int strcmp(const char *s1, const char *s2);
extern int strncmp(const char *s1, const char *s2, size_t n);

typedef struct {
    char *str;
    int id;
} TokenIndex;

typedef struct {
    char** vocab;
    float* vocab_scores;
    TokenIndex *sorted_vocab;
    int vocab_size;
    unsigned int max_token_length;
    unsigned char byte_pieces[512]; 
} Tokenizer;

static Tokenizer tokenizer;
static int tokenizer_loaded = 0;


int str_lookup(char *str, TokenIndex *sorted_vocab, int vocab_size) {
    int left = 0, right = vocab_size - 1;
    while (left <= right) {
        int mid = left + (right - left) / 2;
        int cmp = strcmp(str, sorted_vocab[mid].str);
        if (cmp == 0) {
            return sorted_vocab[mid].id;
        }
        if (cmp < 0) {
            right = mid - 1;
        } else {
            left = mid + 1;
        }
    }
    return -1;
}

void quicksort_tokens(TokenIndex *arr, int low, int high) {
    if (low < high) {
        TokenIndex pivot = arr[high];
        int i = low - 1;
        
        for (int j = low; j < high; j++) {
            if (strcmp(arr[j].str, pivot.str) < 0) {
                i++;
                TokenIndex temp = arr[i];
                arr[i] = arr[j];
                arr[j] = temp;
            }
        }
        
        TokenIndex temp = arr[i + 1];
        arr[i + 1] = arr[high];
        arr[high] = temp;
        
        int pi = i + 1;
        
        quicksort_tokens(arr, low, pi - 1);
        quicksort_tokens(arr, pi + 1, high);
    }
}

int tokenizer_load(const char* tokenizer_path, int vocab_size) {
    print_string("Loading tokenizer: ");
    print_string(tokenizer_path);
    print_string("\n");
    
    FILE* file = fopen(tokenizer_path, "rb");
    if (!file) {
        print_string("Error: Cannot open tokenizer file\n");
        return -1;
    }
    
    tokenizer.vocab_size = vocab_size;
    
    if (fread(&tokenizer.max_token_length, sizeof(int), 1, file) != 1) {
        print_string("Error: Failed to read max_token_length\n");
        fclose(file);
        return -1;
    }
    
    print_string("Vocab size: ");
    print_dec(vocab_size);
    print_string("\n");
    
    tokenizer.vocab = (char**)malloc(vocab_size * sizeof(char*));
    tokenizer.vocab_scores = (float*)malloc(vocab_size * sizeof(float));
    tokenizer.sorted_vocab = (TokenIndex*)malloc(vocab_size * sizeof(TokenIndex));
    
    if (!tokenizer.vocab || !tokenizer.vocab_scores || !tokenizer.sorted_vocab) {
        print_string("Error: malloc failed for tokenizer\n");
        fclose(file);
        return -1;
    }
    
    for (int i = 0; i < vocab_size; i++) {
        if (fread(&tokenizer.vocab_scores[i], sizeof(float), 1, file) != 1) {
            print_string("Error: Failed to read vocab score\n");
            fclose(file);
            return -1;
        }
        
        int len;
        if (fread(&len, sizeof(int), 1, file) != 1) {
            print_string("Error: Failed to read token length\n");
            fclose(file);
            return -1;
        }
        
        tokenizer.vocab[i] = (char*)malloc(len + 1);
        if (!tokenizer.vocab[i]) {
            print_string("Error: malloc failed for token string\n");
            fclose(file);
            return -1;
        }
        
        if (fread(tokenizer.vocab[i], 1, len, file) != (size_t)len) {
            print_string("Error: Failed to read token string\n");
            fclose(file);
            return -1;
        }
        tokenizer.vocab[i][len] = '\0';
        
        tokenizer.sorted_vocab[i].str = tokenizer.vocab[i];
        tokenizer.sorted_vocab[i].id = i;
    }
    
    fclose(file);
    
    print_string("Sorting vocabulary...\n");
    quicksort_tokens(tokenizer.sorted_vocab, 0, vocab_size - 1);
    
    for (int i = 0; i < 256; i++) {
        tokenizer.byte_pieces[i * 2] = (unsigned char)i;
        tokenizer.byte_pieces[i * 2 + 1] = '\0';
    }
    
    tokenizer_loaded = 1;
    print_string("✓ Tokenizer loaded successfully!\n");
    return 0;
}

void encode(char *text, int *tokens, int *n_tokens) {
    if (!tokenizer_loaded) {
        print_string("Error: Tokenizer not loaded\n");
        *n_tokens = 0;
        return;
    }
    
    tokens[0] = 1;
    *n_tokens = 1;
    
    char str_buffer[2];
    str_buffer[1] = '\0';
    
    for (char *c = text; *c != '\0'; c++) {
        str_buffer[0] = *c;
        int id = str_lookup(str_buffer, tokenizer.sorted_vocab, tokenizer.vocab_size);
        
        if (id != -1) {
            tokens[(*n_tokens)++] = id;
        } else {
            tokens[(*n_tokens)++] = (unsigned char)(*c) + 3;
        }
        
        if (*n_tokens >= 255) break;
    }
}


char* decode(int prev_token, int token) {
    if (!tokenizer_loaded) {
        return NULL;
    }
    
    if (token < 0 || token >= tokenizer.vocab_size) {
        return NULL;
    }
    
    char *piece = tokenizer.vocab[token];
    
    if (token < 256) {
        return (char*)&tokenizer.byte_pieces[token * 2];
    }
    
    if (piece[0] == '\0') {
        return NULL;
    }
    
    return piece;
}

void tokenizer_free() {
    if (!tokenizer_loaded) return;
    
    for (int i = 0; i < tokenizer.vocab_size; i++) {
        free(tokenizer.vocab[i]);
    }
    free(tokenizer.vocab);
    free(tokenizer.vocab_scores);
    free(tokenizer.sorted_vocab);
    
    tokenizer_loaded = 0;
}

void tokenizer_init() {
    tokenizer_loaded = 0;
}
