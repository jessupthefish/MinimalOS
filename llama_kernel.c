#include <stdint.h>
#include <stddef.h>
#include "math.h"

//external functions (from kernel)

extern void* malloc(size_t size);
extern void free(void *ptr);
extern void* memset(void *s, int c, size_t n);
extern void* memcpy(void *dest, const void *src, size_t n);
extern void print_string(const char *str);
extern void print_dec(uint32_t n);
extern void print_char(char c);

//file I/O (from fs.h)

typedef struct {
    uint32_t start_sector;
    uint32_t size;
    uint32_t position;
    int in_use;
} FILE;

extern FILE* fopen(const char *filename, const char *mode);
extern size_t fread(void *ptr, size_t size, size_t nmemb, FILE *stream);
extern int fseek(FILE *stream, long offset, int whence);
extern long ftell(FILE *stream);
extern int fclose(FILE *stream);
extern int strcmp(const char *s1, const char *s2);

//tokenizer interface

extern int tokenizer_load(const char* tokenizer_path, int vocab_size);
extern void encode(char *text, int *tokens, int *n_tokens);
extern char* decode(int prev_token, int token);
extern void tokenizer_init();

//math functions

extern float sqrtf(float x);
extern float expf(float x);

//transformer model structures

typedef struct {
    int dim;
    int hidden_dim;
    int n_layers;
    int n_heads;
    int n_kv_heads;
    int vocab_size;
    int seq_len;
} Config;

typedef struct {
    float* token_embedding_table;
    float* rms_att_weight;
    float* rms_ffn_weight;
    float* wq;
    float* wk;
    float* wv;
    float* wo;
    float* w1;
    float* w2;
    float* w3;
    float* rms_final_weight;
    float* freq_cis_real;
    float* freq_cis_imag;
    float* wcls;
} TransformerWeights;

typedef struct {
    float *x;
    float *xb;
    float *xb2;
    float *hb;
    float *hb2;
    float *q;
    float *k;
    float *v;
    float *att;
    float *logits;
    float* key_cache;
    float* value_cache;
} RunState;

typedef struct {
    Config config;
    TransformerWeights weights;
    RunState state;
    float* data;
    size_t file_size;
} Transformer;

//global state

static Transformer transformer;
static int model_loaded = 0;

//generation helper functions

int should_stop_generation(char* piece, int tokens_generated, int min_tokens) {
    if (tokens_generated < min_tokens) {
        return 0;
    }

    if (piece == NULL) return 0;

    int len = 0;
    while (piece[len]) len++;

    if (len > 0) {
        char last = piece[len - 1];
        if (last == '.' || last == '!' || last == '?') {
            return 1;
        }
        if (last == '\n' && tokens_generated > min_tokens * 2) {
            return 1;
        }
    }

    return 0;
}

//neural network operations

void rmsnorm(float* o, float* x, float* weight, int size) {
    float ss = 0.0f;
    for (int j = 0; j < size; j++) {
        ss += x[j] * x[j];
    }
    ss /= size;
    ss += 1e-5f;
    ss = 1.0f / sqrtf(ss);
    for (int j = 0; j < size; j++) {
        o[j] = weight[j] * (ss * x[j]);
    }
}

void softmax(float* x, int size) {
    float max_val = x[0];
    for (int i = 1; i < size; i++) {
        if (x[i] > max_val) {
            max_val = x[i];
        }
    }
    float sum = 0.0f;
    for (int i = 0; i < size; i++) {
        x[i] = expf(x[i] - max_val);
        sum += x[i];
    }
    for (int i = 0; i < size; i++) {
        x[i] /= sum;
    }
}

void matmul(float* xout, float* x, float* w, int n, int d) {
    for (int i = 0; i < d; i++) {
        float val = 0.0f;
        for (int j = 0; j < n; j++) {
            val += w[i * n + j] * x[j];
        }
        xout[i] = val;
    }
}

//transformer forward pass

float* forward(Transformer* transformer, int token, int pos) {
    Config* p = &transformer->config;
    TransformerWeights* w = &transformer->weights;
    RunState* s = &transformer->state;
    float *x = s->x;
    int dim = p->dim;
    int hidden_dim = p->hidden_dim;
    int head_size = dim / p->n_heads;

    //copy token embedding into x
    float* content_row = w->token_embedding_table + token * dim;
    memcpy(x, content_row, dim * sizeof(*x));

    //forward through all layers
    for(int l = 0; l < p->n_layers; l++) {

        //attention rmsnorm
        rmsnorm(s->xb, x, w->rms_att_weight + l*dim, dim);

        //qkv matmuls for this position
        matmul(s->q, s->xb, w->wq + l*dim*dim, dim, dim);
        matmul(s->k, s->xb, w->wk + l*dim*dim, dim, dim);
        matmul(s->v, s->xb, w->wv + l*dim*dim, dim, dim);

        //rope relative positional encoding
        for (int h = 0; h < p->n_heads; h++) {
            float* q = s->q + h * head_size;
            float* k = s->k + h * head_size;
            for (int i = 0; i < head_size; i+=2) {
                float q0 = q[i];
                float q1 = q[i+1];
                float k0 = k[i];
                float k1 = k[i+1];
                float fcr = w->freq_cis_real[pos * head_size/2 + i/2];
                float fci = w->freq_cis_imag[pos * head_size/2 + i/2];
                q[i]   = q0 * fcr - q1 * fci;
                q[i+1] = q0 * fci + q1 * fcr;
                k[i]   = k0 * fcr - k1 * fci;
                k[i+1] = k0 * fci + k1 * fcr;
            }
        }

        //save key,value at this time step (pos) to kv cache
        int loff = l * p->seq_len * dim;
        float* key_cache_row = s->key_cache + loff + pos * dim;
        float* value_cache_row = s->value_cache + loff + pos * dim;
        memcpy(key_cache_row, s->k, dim * sizeof(*key_cache_row));
        memcpy(value_cache_row, s->v, dim * sizeof(*value_cache_row));

        //multihead attention
        for (int h = 0; h < p->n_heads; h++) {
            float* q = s->q + h * head_size;
            float* att = s->att + h * p->seq_len;

            //attention scores for this head
            for (int t = 0; t <= pos; t++) {
                float* k = s->key_cache + loff + t * dim + h * head_size;
                float score = 0.0f;
                for (int i = 0; i < head_size; i++) {
                    score += q[i] * k[i];
                }
                score /= sqrtf(head_size);
                att[t] = score;
            }

            //softmax the scores to get attention weights
            softmax(att, pos + 1);

            //weighted sum of values to get output
            float* xb = s->xb + h * head_size;
            memset(xb, 0, head_size * sizeof(float));
            for (int t = 0; t <= pos; t++) {
                float* v = s->value_cache + loff + t * dim + h * head_size;
                float a = att[t];
                for (int i = 0; i < head_size; i++) {
                    xb[i] += a * v[i];
                }
            }
        }

        //final matmul to get attention output
        matmul(s->xb2, s->xb, w->wo + l*dim*dim, dim, dim);

        //residual connection
        for (int i = 0; i < dim; i++) {
            x[i] += s->xb2[i];
        }

        //ffn rmsnorm
        rmsnorm(s->xb, x, w->rms_ffn_weight + l*dim, dim);

        //ffn
        matmul(s->hb, s->xb, w->w1 + l*dim*hidden_dim, dim, hidden_dim);
        matmul(s->hb2, s->xb, w->w3 + l*dim*hidden_dim, dim, hidden_dim);

        //silu
        for (int i = 0; i < hidden_dim; i++) {
            s->hb[i] = s->hb[i] * (1.0f / (1.0f + expf(-s->hb[i])));
        }

        //element-wise multiply with w3(x)
        for (int i = 0; i < hidden_dim; i++) {
            s->hb[i] = s->hb[i] * s->hb2[i];
        }

        //ffn output
        matmul(s->xb, s->hb, w->w2 + l*dim*hidden_dim, hidden_dim, dim);

        //residual connection
        for (int i = 0; i < dim; i++) {
            x[i] += s->xb[i];
        }
    }

    //final rmsnorm
    rmsnorm(x, x, w->rms_final_weight, dim);

    //classifier into logits
    matmul(s->logits, x, w->wcls, p->dim, p->vocab_size);
    return s->logits;
}

//model loading

int llama_load_model(const char* checkpoint_path) {

    FILE *f = fopen(checkpoint_path, "rb");
    if (!f) {
        print_string("Error: Cannot open file\n");
        return -1;
    }

    fseek(f, 0, 2);
    long file_size = ftell(f);
    fseek(f, 0, 0);

    print_string("File size: ");
    print_dec(file_size / 1024 / 1024);
    print_string(" MB\n");

    Config *config = &transformer.config;
    int config_data[256];
    fread(config_data, sizeof(int), 7, f);

    config->dim = config_data[0];
    config->hidden_dim = config_data[1];
    config->n_layers = config_data[2];
    config->n_heads = config_data[3];
    config->n_kv_heads = config_data[4];
    config->vocab_size = config_data[5];
    config->seq_len = config_data[6];

    print_string("Config: dim=");
    print_dec(config->dim);
    print_string(" layers=");
    print_dec(config->n_layers);
    print_string(" vocab=");
    print_dec(config->vocab_size);
    print_string("\n");

    //negative vocab_size means shared weights
    int shared_weights = config->vocab_size > 0 ? 1 : 0;
    config->vocab_size = shared_weights ? config->vocab_size : -config->vocab_size;

    size_t weights_size = file_size - 7 * sizeof(int);

    print_string("Allocating ");
    print_dec(weights_size / 1024 / 1024);
    print_string(" MB for weights...\n");

    transformer.data = (float*)malloc(weights_size);
    if (!transformer.data) {
        print_string("Error: malloc failed for weights\n");
        fclose(f);
        return -1;
    }

    print_string("Reading weights...\n");
    if (fread(transformer.data, 1, weights_size, f) != weights_size) {
        print_string("Error: failed to read weights\n");
        free(transformer.data);
        fclose(f);
        return -1;
    }
    fclose(f);

    TransformerWeights* w = &transformer.weights;
    float* ptr = transformer.data;

    w->token_embedding_table = ptr;
    ptr += config->vocab_size * config->dim;

    w->rms_att_weight = ptr;
    ptr += config->n_layers * config->dim;

    w->wq = ptr;
    ptr += config->n_layers * config->dim * config->dim;

    w->wk = ptr;
    ptr += config->n_layers * config->dim * config->dim;

    w->wv = ptr;
    ptr += config->n_layers * config->dim * config->dim;

    w->wo = ptr;
    ptr += config->n_layers * config->dim * config->dim;

    w->rms_ffn_weight = ptr;
    ptr += config->n_layers * config->dim;

    w->w1 = ptr;
    ptr += config->n_layers * config->dim * config->hidden_dim;

    w->w2 = ptr;
    ptr += config->n_layers * config->hidden_dim * config->dim;

    w->w3 = ptr;
    ptr += config->n_layers * config->dim * config->hidden_dim;

    w->rms_final_weight = ptr;
    ptr += config->dim;

    w->freq_cis_real = ptr;
    ptr += config->seq_len * config->dim / config->n_heads / 2;

    w->freq_cis_imag = ptr;
    ptr += config->seq_len * config->dim / config->n_heads / 2;

    w->wcls = shared_weights ? w->token_embedding_table : ptr;

    print_string("Allocating run state...\n");
    RunState* s = &transformer.state;
    int kv_dim = (config->dim * config->n_kv_heads) / config->n_heads;

    s->x = (float*)malloc(config->dim * sizeof(float));
    s->xb = (float*)malloc(config->dim * sizeof(float));
    s->xb2 = (float*)malloc(config->dim * sizeof(float));
    s->hb = (float*)malloc(config->hidden_dim * sizeof(float));
    s->hb2 = (float*)malloc(config->hidden_dim * sizeof(float));
    s->q = (float*)malloc(config->dim * sizeof(float));
    s->k = (float*)malloc(kv_dim * sizeof(float));
    s->v = (float*)malloc(kv_dim * sizeof(float));
    s->att = (float*)malloc(config->n_heads * config->seq_len * sizeof(float));
    s->logits = (float*)malloc(config->vocab_size * sizeof(float));
    s->key_cache = (float*)malloc(config->n_layers * config->seq_len * kv_dim * sizeof(float));
    s->value_cache = (float*)malloc(config->n_layers * config->seq_len * kv_dim * sizeof(float));

    if (!s->x || !s->xb || !s->xb2 || !s->hb || !s->hb2 ||
        !s->q || !s->k || !s->v || !s->att || !s->logits ||
        !s->key_cache || !s->value_cache) {
        print_string("Error: malloc failed for run state\n");
    return -1;
        }

        model_loaded = 1;
        print_string("✓ Model loaded successfully!\n");
        return 0;
}

int get_model_vocab_size() {
    if (!model_loaded) {
        return 0;
    }
    return transformer.config.vocab_size;
}

//text generation

/* Throughput reporting.
 *
 * Prefill and decode are separate regimes and get separate numbers: prefill
 * runs the transformer over prompt tokens that are already known, decode runs
 * it once per generated token. Reporting one combined figure hides which one
 * dominates.
 *
 * Integer math only, so tokens/sec is scaled by 100 to keep two decimals
 * without touching the FPU. */
extern uint32_t timer_ms(void);

static uint32_t t_gen_start   = 0;
static uint32_t t_prefill_end = 0;

static void print_rate(const char *label, int tokens, uint32_t ms) {
    print_string(label);
    print_dec((uint32_t)tokens);
    print_string(" tok in ");
    print_dec(ms);
    print_string(" ms");
    if (ms > 0 && tokens > 0) {
        uint32_t hundredths = ((uint32_t)tokens * 100000u) / ms;
        print_string(" = ");
        print_dec(hundredths / 100);
        print_string(".");
        uint32_t frac = hundredths % 100;
        if (frac < 10) print_string("0");
        print_dec(frac);
        print_string(" tok/s");
    }
    print_string("\n");
}

static void report_perf(int n_prompt_tokens, int tokens_generated) {
    uint32_t now = timer_ms();
    print_string("\n--- performance ---\n");
    print_rate("  prefill: ", n_prompt_tokens, t_prefill_end - t_gen_start);
    print_rate("  decode:  ", tokens_generated, now - t_prefill_end);
    print_string("  total:   ");
    print_dec(now - t_gen_start);
    print_string(" ms\n");
}

void llama_generate(const char* prompt, int max_tokens) {
    if (!model_loaded) {
        print_string("Error: No model loaded\n");
        return;
    }

    int tokens[256];
    int n_prompt_tokens = 0;

    char prompt_copy[256];
    int i = 0;
    while (prompt[i] && i < 255) {
        prompt_copy[i] = prompt[i];
        i++;
    }
    prompt_copy[i] = '\0';

    encode(prompt_copy, tokens, &n_prompt_tokens);

    print_string("Prompt tokens: ");
    print_dec(n_prompt_tokens);
    print_string("\nProcessing prompt");

    for (int t = 0; t < n_prompt_tokens; t++) {
        print_char('.');
    }
    print_string("\n\n");

    int min_tokens = 75;

    t_gen_start   = timer_ms();
    t_prefill_end = t_gen_start;   /* updated when prefill finishes */

    int next;
    int token = tokens[0];
    int pos = 0;
    int prev_token = 0;
    int tokens_generated = 0;

    while (pos < n_prompt_tokens + max_tokens && tokens_generated < max_tokens) {

        float* logits = forward(&transformer, token, pos);

        if (pos < n_prompt_tokens - 1) {
            //Still consuming the prompt — teacher-force the next token
            next = tokens[pos + 1];
        } else {
            if (t_prefill_end == t_gen_start)
                t_prefill_end = timer_ms();

            //Greedy argmax sampling
            int max_i = 0;
            float max_p = logits[0];
            for (int i = 1; i < transformer.config.vocab_size; i++) {
                if (logits[i] > max_p) {
                    max_p = logits[i];
                    max_i = i;
                }
            }
            next = max_i;
            tokens_generated++;

            //EOS token (2) means the model is done
            if (next == 2) {
                print_string("\n\n✓ Generation complete (EOS)\n");
                report_perf(n_prompt_tokens, tokens_generated);
                return;
            }

            char* piece = decode(token, next);
            if (piece != NULL) {
                char* p = piece;
                while (*p) {
                    if (*p >= 32 && *p < 127) {
                        print_char(*p);
                    } else if (*p == '\n') {
                        print_char('\n');
                    }
                    p++;
                }

                if (should_stop_generation(piece, tokens_generated, min_tokens)) {
                    print_string("\n\n✓ Generation complete (natural ending)\n");
                    report_perf(n_prompt_tokens, tokens_generated);
                    return;
                }
            }
        }

        prev_token = token;
        token = next;
        pos++;
    }

    print_string("\n\n✓ Generation complete (max tokens)\n");
    report_perf(n_prompt_tokens, tokens_generated);
}

//init

void llama_init() {
    model_loaded = 0;
    memset(&transformer, 0, sizeof(Transformer));
    tokenizer_init();
}
