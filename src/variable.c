#include "variable.h"

#include "lex.h"
#include "codegen.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

LLVMTypeRef lex_type_to_llvm_type(struct codegen *c, enum lex_type type) {
    switch(type) {
        case LEX_I8:
            return LLVMInt8TypeInContext(c->ctx);
        case LEX_I16:
            return LLVMInt16TypeInContext(c->ctx);
        case LEX_I32:
            return LLVMInt32TypeInContext(c->ctx);
        case LEX_I64:
            return LLVMInt64TypeInContext(c->ctx);
        case LEX_F32:
            return LLVMFloatTypeInContext(c->ctx);
        case LEX_F64:
            return LLVMDoubleTypeInContext(c->ctx);
        case LEX_STR_TYPE:
            return LLVMPointerTypeInContext(c->ctx, 0);
        case LEX_VOID:
            return LLVMVoidTypeInContext(c->ctx);
        default:
            return NULL;
    }
}

// -1 = no space; 0 = good; 1 = redeclaration err
// cannot have var, func share name (i32 x, i32 x() {...})
int var_decl(struct codegen *c, LLVMValueRef alloca_ptr, struct var_table *cur_scope, const char *name, int length, enum lex_type type, LLVMValueRef value) {
    struct var_entry *lookup = lookup_table(cur_scope, name, length, false);
    if (lookup != NULL) {
        fprintf(stderr, "codegen err: variable '%.*s' already declared in this scope\n", length, name);
        return 1;
    }
    // LLVMTypeRef llvm_type = lex_type_to_llvm_type(c, type);
    LLVMBuildStore(c->builder, value, alloca_ptr);

    int exit_insert = insert_table_var(cur_scope, name, length, type, alloca_ptr);
    return exit_insert;
}

LLVMValueRef var_read(struct codegen *c, struct var_table *cur_scope, const char *name, int length) {
    // structure allows for lookup to prioritize innermost -> global scope(s)
    struct var_entry *var = lookup_table(cur_scope, name, length, true); 
    if (var == NULL) {
        fprintf(stderr, "codegen err: variable '%.*s' undefined in this scope\n", length, name);
        return NULL;
    }
    LLVMTypeRef llvm_type = lex_type_to_llvm_type(c, var->type);
    if (llvm_type == NULL)
        return NULL;

    char *used_name = malloc((size_t)length + 1);
    if (used_name == NULL)
        return NULL;
    memcpy(used_name, name, (size_t)length);
    used_name[length] = '\0';

    LLVMValueRef loaded = LLVMBuildLoad2(c->builder, llvm_type, var->var.ptr, used_name);
    free(used_name);
    return loaded;
}

void var_write(struct codegen *c, struct var_table *cur_scope, const char *name, int length, LLVMValueRef new_val) {
    struct var_entry *var = lookup_table(cur_scope, name, length, true);
    if (var == NULL) {
        fprintf(stderr, "codegen err: variable '%.*s' undefined in this scope\n", length, name);
        return;
    }
    LLVMBuildStore(c->builder, new_val, var->var.ptr);
}