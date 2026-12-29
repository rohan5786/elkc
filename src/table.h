#ifndef TABLE_H
#define TABLE_H

#include <llvm-c/Core.h>
#include "lex.h"

#include <stdlib.h>
#include <stdbool.h>

#define TABLE_LAYERS 3
// #define FUNC_TABLE_LAYERS 3

enum var_entry_kind {
    TYPE_VAR,
    TYPE_FUNC,
};

struct var_entry {
    const char *name;
    int length;
    enum var_entry_kind kind;
    enum lex_type type; // variable type OR func return type
    
    union {
        // var
        struct {
            LLVMValueRef ptr;
        } var;
        struct {
            LLVMTypeRef llvm_type;
            LLVMValueRef llvm_func;
            enum lex_type *params;
            size_t count; // param count
        } func;
    };
};

struct var_table_layer {
    struct var_entry *entries;
    size_t capacity;
    size_t count;
};

struct var_table {
    struct var_table_layer layers[TABLE_LAYERS];
    struct var_table *parent_scope;
};

struct var_table *init_table(struct var_table *parent_table);
// -1 = no space; 0 = fine; 1 = redeclaration err --- same for var, func
int insert_table_var(struct var_table *table, const char *name, int length, enum lex_type type, LLVMValueRef alloca_ptr);
int insert_table_func(struct var_table *table, const char *name, int length, enum lex_type ret_type, LLVMValueRef func, LLVMTypeRef func_type, enum lex_type *params, size_t param_count);
struct var_entry *lookup_table(struct var_table *table, const char *name, int length, const bool check_parent);
void free_scope(struct var_table *table);
void free_total_scope(struct var_table *table);

#endif