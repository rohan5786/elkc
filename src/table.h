#ifndef TABLE_H
#define TABLE_H

#include <llvm-c/Core.h>
#include "lex.h"

#include <stdlib.h>
#include <stdbool.h>

#define NUM_TABLE_LAYERS 3

struct var_entry {
    const char *name;
    int length;
    enum lex_type type;
    LLVMValueRef ptr; // alloca
};

struct var_table_layer {
    struct var_entry *entries;
    size_t capacity;
    size_t count;
};

struct var_table {
    struct var_table_layer layers[NUM_TABLE_LAYERS];
    struct var_table *parent_scope;
};

struct var_table *init_table(struct var_table *parent_table);
// -1 = no space; 0 = fine; 1 = redeclaration err
int insert_table(struct var_table *table, const char *name, int length, enum lex_type type, LLVMValueRef alloca_ptr);
struct var_entry *lookup_table(struct var_table *table, const char *name, int length, const bool check_parent);
void free_scope(struct var_table *table);
void free_total_scope(struct var_table *table);

#endif