#include "func.h"

#include <llvm-c/Core.h>
#include "table.h"
#include "codegen.h"
#include "variable.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>

// -1 = no space; 0 = good; 1 = redeclaration err
// cannot have var, func share name (i32 x, i32 x() {...})
int func_decl(struct codegen *c, struct var_table *cur_scope, enum lex_type ret_type, enum lex_type *params, size_t param_count, const char *name, int length) {
    struct var_entry *lookup = lookup_table(cur_scope, name, length, false);
    if (lookup != NULL) {
        fprintf(stderr, "codegen err: function '%.*s' already defined in this scope\n", length, name);
        return 1;
    }

    // apparently, dependent on the OS, a non-NULL ptr may be returned if calloc(param_count = 0, ...)
    LLVMTypeRef *llvm_params = param_count > 0 ? calloc(param_count, sizeof(LLVMTypeRef)) : NULL;
    for (size_t i = 0; i < param_count; i++)
        llvm_params[i]= lex_type_to_llvm_type(c, params[i]);
    LLVMTypeRef llvm_ret = lex_type_to_llvm_type(c, ret_type);
    LLVMTypeRef llvm_type = LLVMFunctionType(llvm_ret, llvm_params, param_count, false);
    
    char *name_buf = malloc((size_t) length + 1);
    memcpy(name_buf, name, length);
    name_buf[length] = '\0';
    LLVMValueRef llvm_func = LLVMAddFunction(c->module, name_buf, llvm_type);
    
    free(name_buf);
    free(llvm_params); // LLVM stores a copy internally

    int exit_insert = insert_table_func(cur_scope, name, length, ret_type, llvm_func, llvm_type, params, param_count);
    // cur_scope = init_table(cur_scope); // move scope down after insert
    return exit_insert;
}

// -1 = undefined in scope; 0 = good; 1 = incorrect param count
int func_call(struct codegen *c, struct var_table *cur_scope, LLVMValueRef *params, size_t param_count, const char *name, int length, struct codegen_val *res_val) {
    struct var_entry *func = lookup_table(cur_scope, name, length, true);
    if (func == NULL || func->kind != TYPE_FUNC) {
        fprintf(stderr, "codegen err: function '%.*s' undefined in this scope\n", length, name);
        return -1;
    }
    if (param_count != func->func.count) {
        fprintf(stderr, "codegen err: function '%.*s' expected %zu arguments, got %zu\n", length, name, func->func.count, param_count);
        return 1;
    }
    const bool is_void = func->type == LEX_VOID;
    // don't feel like fancily naming
    LLVMValueRef func_call = LLVMBuildCall2(
        c->builder,
        func->func.llvm_type,
        func->func.llvm_func,
        param_count > 0 ? params : NULL,
        param_count,
        is_void ? "" : "calltmp"
    );

    // need to modify ptrs in codegen_val to be used as well
    *res_val = (struct codegen_val) { .value = is_void ? NULL : func_call, .type = func->type };

    return 0;
}