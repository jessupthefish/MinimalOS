#include <stdint.h>
#include <stddef.h>
#include "nlp.h"
#include "../lib/string.h"
#include "../lib/stdio.h"
#include "../lib/math.h"
#include "../llm/llama_kernel.h"
#include "../llm/tokenizer.h"
#include "../drivers/vga_text.h"

#define NLP_MAX_DIM 512 // generous ceiling; actual dim comes from llama_get_embedding_dim()

// ---------------------------------------------------------------------
// Shared slot extraction: strips a small set of leading/trailing filler
// words from a raw substring, returning what's left with its original
// case intact (so filenames aren't mangled). Matching is done against a
// lowercased copy so "The Desktop folder" strips the same as "the desktop
// folder" would, but the bytes copied into `out` come from `raw` at the
// same offsets (lowering never changes string length).
// ---------------------------------------------------------------------

static const char *leading_fillers[] = {
    "the ", "a ", "an ", "to ", "into ", "please ", "called ", "named ", NULL
};
static const char *trailing_fillers[] = {
    " folder", " directory", " file", NULL
};

static void extract_slot(const char *raw, char *out, size_t out_size) {
    char lower[256];
    strncpy(lower, raw, sizeof(lower) - 1);
    lower[sizeof(lower) - 1] = '\0';
    str_tolower(lower);

    int start = 0;
    int end = (int)strlen(lower);
    while (start < end && lower[start] == ' ') start++;
    while (end > start && lower[end - 1] == ' ') end--;

    for (int iter = 0; iter < 3; iter++) {
        int matched = 0;
        for (int i = 0; leading_fillers[i]; i++) {
            int flen = (int)strlen(leading_fillers[i]);
            if (end - start >= flen && strncmp(lower + start, leading_fillers[i], flen) == 0) {
                start += flen;
                matched = 1;
                break;
            }
        }
        if (!matched) break;
    }
    for (int i = 0; trailing_fillers[i]; i++) {
        int flen = (int)strlen(trailing_fillers[i]);
        if (end - start >= flen && strncmp(lower + end - flen, trailing_fillers[i], flen) == 0) {
            end -= flen;
            break;
        }
    }
    while (start < end && lower[start] == ' ') start++;
    while (end > start && lower[end - 1] == ' ') end--;

    int out_len = end - start;
    if (out_len < 0) out_len = 0;
    if ((size_t)out_len >= out_size) out_len = (int)out_size - 1;
    for (int i = 0; i < out_len; i++) out[i] = raw[start + i];
    out[out_len] = '\0';
}

// Layer 2 has no consumed trigger phrase to anchor on (a whole sentence
// matched an intent by meaning, not a known prefix), so unlike extract_slot
// above it can't just strip a fixed list of leading filler words - an
// unanticipated verb ("take me to...", "duplicate...") would never get
// stripped. Targets overwhelmingly land at the end of a sentence instead,
// so this walks backward from the end and returns the last word that isn't
// itself a filler noun ("folder"/"directory"/"file"), skipping up to two of
// those before giving up.
static void extract_last_word(const char *input, char *out, size_t out_size) {
    char lower[256];
    strncpy(lower, input, sizeof(lower) - 1);
    lower[sizeof(lower) - 1] = '\0';
    str_tolower(lower);

    int len = (int)strlen(lower);
    while (len > 0 && (lower[len - 1] == ' ' || lower[len - 1] == '.' || lower[len - 1] == '!' || lower[len - 1] == '?')) len--;

    int end = len;
    for (int attempts = 0; attempts < 3; attempts++) {
        int start = end;
        while (start > 0 && lower[start - 1] != ' ') start--;
        if (start == end) break;

        int wlen = end - start;
        int is_filler_noun = (wlen == 6 && strncmp(lower + start, "folder", 6) == 0) ||
                              (wlen == 9 && strncmp(lower + start, "directory", 9) == 0) ||
                              (wlen == 4 && strncmp(lower + start, "file", 4) == 0);
        if (!is_filler_noun) {
            int out_len = wlen;
            if ((size_t)out_len >= out_size) out_len = (int)out_size - 1;
            for (int i = 0; i < out_len; i++) out[i] = input[start + i];
            out[out_len] = '\0';
            return;
        }
        end = start;
        while (end > 0 && lower[end - 1] == ' ') end--;
    }
    out[0] = '\0';
}

// Splits `input` on the first of " to "/" as "/" into " it contains (case
// insensitive), running each side through extract_last_word() - Layer 2's
// two-argument intents (cp/mv) have no consumed trigger either, same
// reasoning as extract_last_word above.
static int split_two_slots(const char *input, char *slot_a, size_t a_size, char *slot_b, size_t b_size) {
    char lower[256];
    strncpy(lower, input, sizeof(lower) - 1);
    lower[sizeof(lower) - 1] = '\0';
    str_tolower(lower);

    static const char *markers[] = {" to ", " as ", " into ", NULL};
    for (int m = 0; markers[m]; m++) {
        char *pos = strstr(lower, markers[m]);
        if (!pos) continue;

        int split = (int)(pos - lower);
        int mlen = (int)strlen(markers[m]);

        char raw_a[256];
        int alen = split;
        if (alen >= (int)sizeof(raw_a)) alen = sizeof(raw_a) - 1;
        for (int i = 0; i < alen; i++) raw_a[i] = input[i];
        raw_a[alen] = '\0';

        char raw_b[256];
        strncpy(raw_b, input + split + mlen, sizeof(raw_b) - 1);
        raw_b[sizeof(raw_b) - 1] = '\0';

        extract_last_word(raw_a, slot_a, a_size);
        extract_last_word(raw_b, slot_b, b_size);
        if (slot_a[0] && slot_b[0]) return 1;
    }
    return 0;
}

// ---------------------------------------------------------------------
// Layer 1: deterministic trigger-phrase patterns.
// ---------------------------------------------------------------------

typedef struct { const char *trigger; const char *mid; const char *cmd; } two_slot_pattern_t;
typedef struct { const char *trigger; const char *cmd; } one_slot_pattern_t;
typedef struct { const char *phrase; const char *cmd; } zero_slot_pattern_t;

// Checked before the one-slot patterns below: "move to X" only matches if
// the word right after "move" is literally "to" (an 8-char prefix match),
// while "move X to Y" requires a non-empty slot before " to " - the two
// naturally can't both match the same input, so ordering here is for
// clarity, not correctness.
static const two_slot_pattern_t two_slot_patterns[] = {
    {"copy ", " to ", "cp"},
    {"copy ", " as ", "cp"},
    {"duplicate ", " as ", "cp"},
    {"duplicate ", " to ", "cp"},
    {"rename ", " to ", "mv"},
    {"rename ", " as ", "mv"},
    {"move ", " to ", "mv"},
};

static const one_slot_pattern_t one_slot_patterns[] = {
    {"move to ", "cd"}, {"go to ", "cd"}, {"cd to ", "cd"}, {"navigate to ", "cd"}, {"switch to ", "cd"}, {"open ", "cd"},
    {"make a folder called ", "mkdir"}, {"make a directory called ", "mkdir"}, {"create a folder called ", "mkdir"},
    {"create a folder named ", "mkdir"}, {"new folder ", "mkdir"}, {"make a new folder ", "mkdir"},
    {"make a file called ", "touch"}, {"create a file called ", "touch"}, {"create a file named ", "touch"},
    {"new file ", "touch"}, {"make a new file ", "touch"},
    {"show me ", "cat"}, {"read ", "cat"}, {"what's in ", "cat"}, {"display ", "cat"},
    {"delete ", "rm"}, {"remove ", "rm"}, {"get rid of ", "rm"},
    {"say ", "echo"}, {"print ", "echo"},
};

static const zero_slot_pattern_t zero_slot_patterns[] = {
    {"go back", "cd .."}, {"go up", "cd .."}, {"go home", "cd .."}, {"go to root", "cd .."},
    {"list files", "lsm"}, {"what files are here", "lsm"}, {"what's here", "lsm"},
    {"how much memory", "meminfo"}, {"how much memory do i have", "meminfo"}, {"show memory", "meminfo"},
    {"how long has this been running", "uptime"}, {"show uptime", "uptime"}, {"how long have you been on", "uptime"},
    {"clear the screen", "clear"}, {"clear screen", "clear"},
    {"quit", "exit"}, {"shut down", "exit"}, {"turn off", "exit"}, {"power off", "exit"},
    {"what can you do", "help"}, {"help me", "help"}, {"show commands", "help"},
};

#define NLP_NUM_TWO_SLOT (sizeof(two_slot_patterns) / sizeof(two_slot_patterns[0]))
#define NLP_NUM_ONE_SLOT (sizeof(one_slot_patterns) / sizeof(one_slot_patterns[0]))
#define NLP_NUM_ZERO_SLOT (sizeof(zero_slot_patterns) / sizeof(zero_slot_patterns[0]))

static int try_pattern_match(const char *input, char *out) {
    char lower[256];
    strncpy(lower, input, sizeof(lower) - 1);
    lower[sizeof(lower) - 1] = '\0';
    str_tolower(lower);

    size_t llen = strlen(lower);
    while (llen > 0 && (lower[llen - 1] == ' ' || lower[llen - 1] == '.' || lower[llen - 1] == '!' || lower[llen - 1] == '?')) {
        lower[--llen] = '\0';
    }

    for (size_t i = 0; i < NLP_NUM_ZERO_SLOT; i++) {
        if (strcmp(lower, zero_slot_patterns[i].phrase) == 0) {
            strncpy(out, zero_slot_patterns[i].cmd, NLP_OUT_SIZE - 1);
            out[NLP_OUT_SIZE - 1] = '\0';
            return 1;
        }
    }

    for (size_t i = 0; i < NLP_NUM_TWO_SLOT; i++) {
        size_t tlen = strlen(two_slot_patterns[i].trigger);
        if (strncmp(lower, two_slot_patterns[i].trigger, tlen) != 0) continue;
        char *mid = strstr(lower + tlen, two_slot_patterns[i].mid);
        if (!mid) continue;

        size_t a_end = (size_t)(mid - lower);
        size_t mlen = strlen(two_slot_patterns[i].mid);
        size_t b_start = a_end + mlen;
        if (a_end <= tlen || b_start >= llen) continue;

        char raw_a[256], raw_b[256];
        size_t alen = a_end - tlen;
        if (alen >= sizeof(raw_a)) alen = sizeof(raw_a) - 1;
        for (size_t k = 0; k < alen; k++) raw_a[k] = input[tlen + k];
        raw_a[alen] = '\0';

        size_t blen = llen - b_start;
        if (blen >= sizeof(raw_b)) blen = sizeof(raw_b) - 1;
        for (size_t k = 0; k < blen; k++) raw_b[k] = input[b_start + k];
        raw_b[blen] = '\0';

        char slot_a[128], slot_b[128];
        extract_slot(raw_a, slot_a, sizeof(slot_a));
        extract_slot(raw_b, slot_b, sizeof(slot_b));
        if (slot_a[0] && slot_b[0]) {
            snprintf(out, NLP_OUT_SIZE, "%s %s %s", two_slot_patterns[i].cmd, slot_a, slot_b);
            return 1;
        }
    }

    for (size_t i = 0; i < NLP_NUM_ONE_SLOT; i++) {
        size_t tlen = strlen(one_slot_patterns[i].trigger);
        if (strncmp(lower, one_slot_patterns[i].trigger, tlen) != 0 || llen <= tlen) continue;

        char raw[256];
        size_t slen = llen - tlen;
        if (slen >= sizeof(raw)) slen = sizeof(raw) - 1;
        for (size_t k = 0; k < slen; k++) raw[k] = input[tlen + k];
        raw[slen] = '\0';

        char slot[128];
        extract_slot(raw, slot, sizeof(slot));
        if (slot[0]) {
            snprintf(out, NLP_OUT_SIZE, "%s %s", one_slot_patterns[i].cmd, slot);
            return 1;
        }
    }

    return 0;
}

// ---------------------------------------------------------------------
// Layer 2: embedding similarity against the loaded model's real token
// embeddings. Only tried when layer 1 finds no match.
// ---------------------------------------------------------------------

typedef struct { const char *cmd; int arg_count; } nlp_intent_t;

static const nlp_intent_t intents[] = {
    /* 0 */ {"cd", 1},
    /* 1 */ {"mkdir", 1},
    /* 2 */ {"touch", 1},
    /* 3 */ {"cat", 1},
    /* 4 */ {"rm", 1},
    /* 5 */ {"cp", 2},
    /* 6 */ {"mv", 2},
    /* 7 */ {"lsm", 0},
    /* 8 */ {"meminfo", 0},
    /* 9 */ {"uptime", 0},
    /* 10 */ {"clear", 0},
    /* 11 */ {"echo", 1},
    /* 12 */ {"exit", 0},
    /* 13 */ {"help", 0},
};
#define NLP_NUM_INTENTS (sizeof(intents) / sizeof(intents[0]))
#define NLP_SIMILARITY_THRESHOLD 0.55f

// Several reference phrasings per intent rather than one, each embedded
// separately - a query's score for an intent is the *best* of its phrases,
// not a single fixed description. One phrase per intent turned out to let
// a single generically-worded reference ("change the current folder or
// directory") win too broadly across unrelated queries in this small,
// story-trained embedding space; several more specific, diverse phrasings
// per intent gives each class a more representative footprint instead.
typedef struct { int intent; const char *phrase; } nlp_phrase_t;

// Empirically chosen: tried three phrase-set designs (this single-
// descriptive-phrase-per-intent version, a multi-phrase max-pooled
// version, and a short content-word-dense version) and measured actual
// nlp-test accuracy for each rather than assuming - this one scored best.
// The other two didn't just tie, they made things worse (an unrelated
// intent started winning with high confidence on unrelated queries),
// which is itself informative: this model's embeddings for command-domain
// vocabulary are genuinely noisy, not just imprecisely worded on this
// pass, since re-wording moved the failures around rather than fixing them.
static const nlp_phrase_t phrases[] = {
    {0, "change the current folder or directory"},
    {1, "create a new folder or directory"},
    {2, "create a new empty file"},
    {3, "show or display the contents of a file"},
    {4, "delete or remove a file or folder"},
    {5, "copy a file"},
    {6, "rename or move a file"},
    {7, "list the files in the current folder"},
    {8, "show how much memory is available"},
    {9, "show how long the system has been running"},
    {10, "clear the screen"},
    {11, "print or say a message"},
    {12, "quit or shut down the system"},
    {13, "show available commands"},
};
#define NLP_NUM_PHRASES (sizeof(phrases) / sizeof(phrases[0]))

static float phrase_embeddings[NLP_NUM_PHRASES][NLP_MAX_DIM];
static int embeddings_ready = 0;
static int cached_dim = 0;

// Encodes text and average-pools its token embedding rows (skipping index
// 0, the BOS token encode() always inserts, since it carries no meaning
// tied to the sentence itself) - no transformer forward pass needed, just
// embedding-table lookups, so this is fast even in this environment.
static void compute_embedding(const char *text, float *out, int dim) {
    char buf[256];
    strncpy(buf, text, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    int tokens[256];
    int n_tokens = 0;
    encode(buf, tokens, &n_tokens);

    const float *table = llama_get_embedding_table();
    for (int d = 0; d < dim; d++) out[d] = 0.0f;

    int count = 0;
    for (int t = 1; t < n_tokens; t++) {
        const float *row = table + (size_t)tokens[t] * (size_t)dim;
        for (int d = 0; d < dim; d++) out[d] += row[d];
        count++;
    }
    if (count > 0) {
        for (int d = 0; d < dim; d++) out[d] /= (float)count;
    }
}

static void ensure_intent_embeddings_cached(int dim) {
    if (embeddings_ready && cached_dim == dim) return;
    for (size_t i = 0; i < NLP_NUM_PHRASES; i++) {
        compute_embedding(phrases[i].phrase, phrase_embeddings[i], dim);
    }
    embeddings_ready = 1;
    cached_dim = dim;
}

static float cosine_sim(const float *a, const float *b, int dim) {
    float dot = 0.0f, na = 0.0f, nb = 0.0f;
    for (int i = 0; i < dim; i++) {
        dot += a[i] * b[i];
        na += a[i] * a[i];
        nb += b[i] * b[i];
    }
    if (na <= 0.0f || nb <= 0.0f) return 0.0f;
    return dot / (sqrtf(na) * sqrtf(nb));
}

static int try_embedding_match(const char *input, char *out) {
    if (!llama_is_loaded()) {
        print_string("Loading language model for natural language understanding...\n");
        if (llama_load_model("stories15m.bin") != 0) {
            return 0;
        }
        if (tokenizer_load("tokenizer.bin", get_model_vocab_size()) != 0) {
            return 0;
        }
    }

    int dim = llama_get_embedding_dim();
    if (dim <= 0 || dim > NLP_MAX_DIM) return 0;
    ensure_intent_embeddings_cached(dim);

    float query[NLP_MAX_DIM];
    compute_embedding(input, query, dim);

    // Each intent's score is the best of its several reference phrases,
    // not a single fixed description (see the `phrases` table comment).
    float intent_best[NLP_NUM_INTENTS];
    for (size_t i = 0; i < NLP_NUM_INTENTS; i++) intent_best[i] = -2.0f;
    for (size_t p = 0; p < NLP_NUM_PHRASES; p++) {
        float score = cosine_sim(query, phrase_embeddings[p], dim);
        int idx = phrases[p].intent;
        if (score > intent_best[idx]) intent_best[idx] = score;
    }

    int best = -1;
    float best_score = -2.0f;
    for (size_t i = 0; i < NLP_NUM_INTENTS; i++) {
        if (intent_best[i] > best_score) {
            best_score = intent_best[i];
            best = (int)i;
        }
    }
    if (best < 0 || best_score < NLP_SIMILARITY_THRESHOLD) return 0;

    const nlp_intent_t *intent = &intents[best];
    if (intent->arg_count == 0) {
        strncpy(out, intent->cmd, NLP_OUT_SIZE - 1);
        out[NLP_OUT_SIZE - 1] = '\0';
        return 1;
    } else if (intent->arg_count == 1) {
        char slot[128];
        extract_last_word(input, slot, sizeof(slot));
        if (!slot[0]) return 0;
        snprintf(out, NLP_OUT_SIZE, "%s %s", intent->cmd, slot);
        return 1;
    } else {
        char slot_a[128], slot_b[128];
        if (!split_two_slots(input, slot_a, sizeof(slot_a), slot_b, sizeof(slot_b))) return 0;
        snprintf(out, NLP_OUT_SIZE, "%s %s %s", intent->cmd, slot_a, slot_b);
        return 1;
    }
}

int nlp_try_translate(const char *input, char *out) {
    if (try_pattern_match(input, out)) return 1;
    if (try_embedding_match(input, out)) return 1;
    return 0;
}
