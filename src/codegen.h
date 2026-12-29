#ifndef CODEGEN_H
#define CODEGEN_H

#include <llvm-c/Core.h>
#include "ast.h"
#include "table.h"

#include <stdbool.h>

// since parse.c only handles node formation, type checking needs to be done here.
// the structure will be: for loop through ast_node_list *stmt_list (since rep, if, ... statements package into 1 node)
// for each ast_node *root_node in the list, consider its ast_kind.
// (at the moment, arithmetic expr are the only supported ones. so we will 'cheat' and 'printf' the expression evaluation)
// dependent on the kind, generate the LLVM IR by processing top-down
// (note that evaluation of literals is done using the various strto[datatype] methods C headers offer)

struct codegen {
    LLVMContextRef ctx;
    LLVMBuilderRef builder;
    LLVMModuleRef module;
    bool had_error;
    struct var_table *scope;
    enum lex_type current_ret_type;
    // printf stuff added later (don't cheat)
    LLVMValueRef printf_func;
    LLVMTypeRef printf_type;
    LLVMValueRef i32_fmt, i64_fmt, f64_fmt, str_fmt; // format slots
};

struct codegen_val {
    LLVMValueRef value;
    enum lex_type type; // strictly datatypes
};

// this will generate the LLVM IR for some <file_name>.elk
bool codegen_module(struct ast_node_list *stmt_list, const char *file_name);

#endif