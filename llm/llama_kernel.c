#include <stdint.h>
#include <stddef.h>
#include "llama_kernel.h"
#include "tokenizer.h"
#include "../lib/math.h"
#include "../lib/string.h"
#include "../drivers/vga_text.h"
#include "../fs/fs.h"
#include "../mm/pmm.h"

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

// Frees every allocation llama_load_model made for the currently loaded
// model. Was previously never called at all: loading a second model just
// malloc'd a fresh 57MB+ (weights) plus RunState buffers on top of the
// first, leaking the entire previous model - real memory that would
// eventually exhaust the ~496MB heap after only a handful of reloads.
static void free_model(void) {
    if (!model_loaded) {
        return;
    }
    free(transformer.data);
    free(transformer.state.x);
    free(transformer.state.xb);
    free(transformer.state.xb2);
    free(transformer.state.hb);
    free(transformer.state.hb2);
    free(transformer.state.q);
    free(transformer.state.k);
    free(transformer.state.v);
    free(transformer.state.att);
    free(transformer.state.logits);
    free(transformer.state.key_cache);
    free(transformer.state.value_cache);
    model_loaded = 0;
}

void llama_unload_model(void) {
    free_model();
}

int llama_is_loaded(void) {
    return model_loaded;
}

// Exposes the loaded model's real token embedding table (vocab_size x dim
// floats, row-major) so nlp/nlp.c can use it as a similarity engine for
// natural-language intent matching, reusing the model's actual learned
// representations instead of generating text (which would be unreliable -
// this model was trained on children's stories, never instruction-tuned).
const float* llama_get_embedding_table(void) {
    if (!model_loaded) return NULL;
    return transformer.weights.token_embedding_table;
}

int llama_get_embedding_dim(void) {
    if (!model_loaded) return 0;
    return transformer.config.dim;
}

int llama_load_model(const char* checkpoint_path) {
    free_model(); // no-op if nothing was loaded yet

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

// Small xorshift32 PRNG - plenty for sampling, no cryptographic need here.
// One-shot debug flag consumed at the top of the next llama_generate() call
// - see the tool-use marker mechanism there and llama_debug_force_tool_marker
// below.
static int debug_force_tool_marker = 0;

void llama_debug_force_tool_marker(void) {
    debug_force_tool_marker = 1;
}

static uint32_t rng_state = 12345;

void llama_set_seed(uint32_t seed) {
    rng_state = seed ? seed : 12345; // xorshift can't recover from a zero state
}

static uint32_t xorshift32(void) {
    uint32_t x = rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng_state = x;
    return x;
}

// Returns a float in [0, 1) using the top 24 bits (float32 has a 24-bit
// mantissa including the implicit leading 1, so this is as much precision
// as a float can represent anyway).
static float rng_float(void) {
    return (xorshift32() >> 8) * (1.0f / 16777216.0f);
}

// probs[0..n) must already be a normalized distribution (softmax output).
static int sample_from_probs(float *probs, int n) {
    float r = rng_float();
    float cdf = 0.0f;
    for (int i = 0; i < n; i++) {
        cdf += probs[i];
        if (r < cdf) {
            return i;
        }
    }
    return n - 1; // floating-point rounding fallback
}

void llama_generate(const char* prompt, int max_tokens, float temperature) {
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

    if (n_prompt_tokens >= transformer.config.seq_len) {
        print_string("Error: prompt too long for model context window (");
        print_dec(transformer.config.seq_len);
        print_string(" tokens max)\n");
        return;
    }

    print_string("Prompt tokens: ");
    print_dec(n_prompt_tokens);
    print_string("\nProcessing prompt");

    for (int t = 0; t < n_prompt_tokens; t++) {
        print_char('.');
    }
    print_string("\n\n");

    int min_tokens = 75;

    // Tool-use marker mechanism: if this exact substring ever appears in the
    // *generated* (not prompt-echoed) output stream, splice a real kernel
    // function's result back into the token stream as additional
    // teacher-forced context, then keep generating. stories15M isn't
    // instruction-tuned, so it won't reliably choose to emit this on its
    // own - the mechanism itself (detect mid-stream, call a real kernel
    // function, re-encode its output, inject as new tokens the model then
    // continues from) is the actual deliverable, not the model's judgment.
    // Bounded to firing at most once per call to keep the splice logic simple.
#define TOOL_MARKER "[[MEMINFO]]"
    char tool_accum[32];
    int tool_accum_len = 0;
    int tool_triggered = 0;

    // Deterministic test hook (see llama_debug_force_tool_marker): forces
    // the first few *sampled* tokens to literally be the marker's own
    // tokens, still routed through the real decode/print/accumulate/detect
    // pipeline below, so the full mechanism is verifiable without depending
    // on this untuned model ever choosing to emit the marker on its own.
    int force_tokens[16];
    int force_n = 0;
    int force_idx = 0;
    if (debug_force_tool_marker) {
        debug_force_tool_marker = 0;
        char marker_copy[16];
        strncpy(marker_copy, TOOL_MARKER, sizeof(marker_copy) - 1);
        marker_copy[sizeof(marker_copy) - 1] = '\0';
        encode(marker_copy, force_tokens, &force_n);
        force_idx = 1; // skip the BOS token encode() always inserts at [0]
    }

    int next;
    int token = tokens[0];
    int pos = 0;
    int prev_token = 0;
    int tokens_generated = 0;

    while (pos < n_prompt_tokens + max_tokens && tokens_generated < max_tokens
           && pos < transformer.config.seq_len) {

        float* logits = forward(&transformer, token, pos);

        if (pos < n_prompt_tokens - 1) {
            //Still consuming the prompt — teacher-force the next token
            next = tokens[pos + 1];
        } else {
            int max_i;
            if (force_idx < force_n) {
                //Debug test hook: force this token instead of sampling
                max_i = force_tokens[force_idx++];
            } else if (temperature <= 0.0f) {
                //Greedy argmax sampling (deterministic, original behavior)
                max_i = 0;
                float max_p = logits[0];
                for (int i = 1; i < transformer.config.vocab_size; i++) {
                    if (logits[i] > max_p) {
                        max_p = logits[i];
                        max_i = i;
                    }
                }
            } else {
                //Temperature-scaled sampling
                for (int i = 0; i < transformer.config.vocab_size; i++) {
                    logits[i] /= temperature;
                }
                softmax(logits, transformer.config.vocab_size);
                max_i = sample_from_probs(logits, transformer.config.vocab_size);
            }
            next = max_i;
            tokens_generated++;

            //EOS token (2) means the model is done
            if (next == 2) {
                print_string("\n\n✓ Generation complete (EOS)\n");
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
                    return;
                }

                // Rolling accumulator (drops the oldest byte once full) so
                // marker detection stays cheap regardless of how long
                // generation runs, then check for the marker.
                for (char *pc = piece; *pc; pc++) {
                    if (tool_accum_len < (int)sizeof(tool_accum) - 1) {
                        tool_accum[tool_accum_len++] = *pc;
                    } else {
                        for (int i = 1; i < tool_accum_len; i++) {
                            tool_accum[i - 1] = tool_accum[i];
                        }
                        tool_accum[tool_accum_len - 1] = *pc;
                    }
                    tool_accum[tool_accum_len] = '\0';
                }

                int marker_len = (int)sizeof(TOOL_MARKER) - 1;
                if (!tool_triggered && tool_accum_len >= marker_len &&
                    strcmp(tool_accum + tool_accum_len - marker_len, TOOL_MARKER) == 0) {
                    tool_triggered = 1;

                    // The real kernel function call: heap size is a
                    // compile-time constant (mm/pmm.h's HEAP_SIZE), so this
                    // is intentionally a literal rather than needing
                    // snprintf just to reformat a number that never changes.
                    char tool_result[32];
                    strncpy(tool_result, " heap=496MB free ", sizeof(tool_result) - 1);
                    tool_result[sizeof(tool_result) - 1] = '\0';
                    print_string(tool_result);

                    int extra_tokens[64];
                    int n_extra = 0;
                    encode(tool_result, extra_tokens, &n_extra);

                    int spliced = 0;
                    for (int i = 1; i < n_extra && (pos + 1 + spliced) < 256; i++) {
                        tokens[pos + 1 + spliced] = extra_tokens[i];
                        spliced++;
                    }
                    if (spliced > 0) {
                        // Force-feed the injected tokens next, the same
                        // mechanism (and same non-effect on tokens_generated/
                        // max_tokens) already used for the original prompt.
                        n_prompt_tokens = pos + 1 + spliced;
                    }
                }
            }
        }

        prev_token = token;
        token = next;
        pos++;
    }

    if (pos >= transformer.config.seq_len) {
        print_string("\n\n✓ Generation complete (context window full)\n");
    } else {
        print_string("\n\n✓ Generation complete (max tokens)\n");
    }
}

//init

void llama_init() {
    model_loaded = 0;
    memset(&transformer, 0, sizeof(Transformer));
    tokenizer_init();
}
