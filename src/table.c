#include "table.h"

// #include <stdlib.h> // perhaps not necessary (?)
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <stdbool.h>

#define SEED_0 1156
#define SEED_1 5083
#define SEED_2 7461

#define FNV_OFFSET_BASIS 2166136261u
#define FNV_PRIME 16777619u

// fnv-1a for speed alone
static uint32_t hash(const char* key, int length, int tier_index) {
    uint32_t hash = FNV_OFFSET_BASIS;
    hash += (tier_index < 1) ? SEED_0 : ((tier_index < 2) ? SEED_1 : SEED_2);
    for (int i = 0; i < length; i++) {
        hash ^= (uint8_t) key[i];
        hash *= FNV_PRIME;
    }
    return hash;
}

struct var_table *init_table(struct var_table *parent_table) {
    struct var_table *new_table = malloc(sizeof(struct var_table));
    new_table->parent_scope = parent_table;
    for (int i = 6; i > 3; i--) {
        new_table->layers[6 - i].capacity = (1 << i); // constant, separates layers
        new_table->layers[6 - i].count = 0;
        new_table->layers[6 - i].entries = calloc((1 << i), sizeof(struct var_entry));
    }
    return new_table;
}

struct var_entry *lookup_table(struct var_table *table, const char *name, int length, const bool check_parent) {
    struct var_table *cur_scope = table;
    while (cur_scope != NULL) {
        for (size_t i = 0; i < TABLE_LAYERS; i++) {
            struct var_table_layer *cur_layer = &cur_scope->layers[i];

            uint32_t hash_val = hash(name, length, i);
            uint32_t index = hash_val % cur_layer->capacity;

            int probes = 0;
            while (cur_layer->entries[index].name != NULL && (size_t) probes++ < cur_layer->capacity) {
                struct var_entry *cur_entry = &cur_layer->entries[index];
                if (cur_entry->length == length && memcmp(cur_entry->name, name, length) == 0)
                    return cur_entry;
                index = (index + 1) % cur_layer->capacity;
            }
        }
        cur_scope = check_parent ? cur_scope->parent_scope : NULL;
    }
    return NULL;
}

// -1 = no space; 0 = fine; 1 = redeclaration err
// type is VAR type
int insert_table_var(struct var_table *table, const char *name, int length, enum lex_type type, LLVMValueRef alloca_ptr) {
    for (size_t i = 0; i < TABLE_LAYERS; i++) {
        struct var_table_layer *cur_layer = &table->layers[i];
        // don't let the top layer get full
        if (cur_layer->count > 0.85 * cur_layer->capacity && i < 2)
            continue;
        const uint32_t cur_hash = hash(name, length, i);
        uint32_t index = cur_hash % cur_layer->capacity;
            
        int num_probes = 0;
        while (cur_layer->entries[index].name != NULL) {
            struct var_entry *cur_entry = &cur_layer->entries[index];
            if (cur_entry->length == length && memcmp(cur_entry->name, name, (size_t) length) == 0)
                return 1;
            if (++num_probes > 8 && i < 2)
                break;
            if ((size_t)num_probes >= cur_layer->capacity)
                return -1;
            index = (index + 1) % cur_layer->capacity;
        }
        if (cur_layer->entries[index].name != NULL && i < 2)
            continue;

        cur_layer->entries[index] = (struct var_entry) {
            .length = length,
            .name = name,
            .kind = TYPE_VAR,
            .type = type,
            .var = { .ptr = alloca_ptr },
        };
        cur_layer->count++;
        return 0;
    }
    return -1;
}

// type is RET TYPE
int insert_table_func(struct var_table *table, const char *name, int length, enum lex_type ret_type, LLVMValueRef func, LLVMTypeRef func_type, enum lex_type *params, size_t param_count) {
    for (size_t i = 0; i < TABLE_LAYERS; i++) {
        struct var_table_layer *cur_layer = &table->layers[i];
        // don't let the top layer get full
        if (cur_layer->count > 0.85 * cur_layer->capacity && i < 2)
            continue;
        const uint32_t cur_hash = hash(name, length, i);
        uint32_t index = cur_hash % cur_layer->capacity;
            
        int num_probes = 0;
        while (cur_layer->entries[index].name != NULL) {
            struct var_entry *cur_entry = &cur_layer->entries[index];
            if (cur_entry->length == length && memcmp(cur_entry->name, name, (size_t) length) == 0)
                return 1;
            if (++num_probes > 8 && i < 2)
                break;
            if ((size_t)num_probes >= cur_layer->capacity)
                return -1;
            index = (index + 1) % cur_layer->capacity;
        }
        if (cur_layer->entries[index].name != NULL && i < 2)
            continue;

        cur_layer->entries[index] = (struct var_entry) {
            .length = length,
            .name = name,
            .kind = TYPE_FUNC,
            .type = ret_type,
            .func = { .llvm_func = func, .llvm_type = func_type, .params = params, .count = param_count },
        };
        cur_layer->count++;
        return 0;
    }
    return -1;

}

void free_scope(struct var_table *table) {
    if (table == NULL) return;
    for (size_t i = 0; i < TABLE_LAYERS; i++) {
        free(table->layers[i].entries);
    }
    free(table);
}

void free_total_scope(struct var_table *table) {
    while (table != NULL) {
        struct var_table *parent = table->parent_scope;
        free_scope(table);
        table = parent;
    }
}