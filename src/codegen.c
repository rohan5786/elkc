#include "codegen.h"

#include "lex.h"
#include "ast.h"

#include <llvm-c/Core.h>
#include <llvm-c/Analysis.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <errno.h> // for error checking exactly
#include <stdint.h>

// i think this err formatting works
static struct codegen_val codegen_err(struct codegen *c, const struct lex_token *token, const char *msg) {
    c->had_error = true;
    if (token != NULL) 
        fprintf(stderr, "[line %d] codegen err: %s (at '%.*s')\n", token->line, msg, (int) token->length, token->start);
    else
        fprintf(stderr, "codegen err: %s\n", msg);
    return (struct codegen_val) {.value = NULL, .type = LEX_ERROR};
}

// printf helpers
static void define_printf(struct codegen *c) {
    if (c->printf_func != NULL)
        return;
    // default i32_type
    LLVMTypeRef i32_type = LLVMInt32TypeInContext(c->ctx);
    LLVMTypeRef param_types[] = {LLVMPointerTypeInContext(c->ctx, 0)};
    c->printf_type = LLVMFunctionType(i32_type, param_types, 1, 1); // CAN accept variable # args
    c->printf_func= LLVMAddFunction(c->module, "printf", c->printf_type);
}

static LLVMValueRef get_format(struct codegen *c, LLVMValueRef *format_slot, const char *format, const char *name) {
    if (*format_slot == NULL)
        *format_slot = LLVMBuildGlobalStringPtr(c->builder, format, name);
    return *format_slot;
}

static void emit_print(struct codegen *c, struct codegen_val val) {
    define_printf(c);
    LLVMValueRef arg_format = NULL;
    LLVMValueRef arg_val = val.value;

    switch (val.type) {
        case LEX_I8:
        case LEX_I16:
            // fill in the bits. what am i supposed to name this??
            arg_val = LLVMBuildSExt(c->builder, val.value, LLVMInt32TypeInContext(c->ctx), "isext");
            arg_format = get_format(c, &c->i32_fmt, "%d\n", "i32_fmt");
            break;
        case LEX_I32:
            arg_format = get_format(c, &c->i32_fmt, "%d\n", "i32_fmt");
            break;
        case LEX_I64:
            arg_format = get_format(c, &c->i64_fmt, "%lld\n", "i64_fmt");
            break;
        case LEX_F32:
            arg_val = LLVMBuildFPExt(c->builder, val.value, LLVMDoubleTypeInContext(c->ctx), "fpext");
            arg_format = get_format(c, &c->f64_fmt, "%f\n", "f64_fmt");
            break;
        case LEX_F64:
            arg_format = get_format(c, &c->f64_fmt, "%f\n", "f64_fmt");
            break;
        default:
            codegen_err(c, NULL, "cannot print unsupported datatype");
            return;
    }
    // call it
    LLVMValueRef printf_args[] = {arg_format, arg_val};
    LLVMBuildCall2(c->builder, c->printf_type, c->printf_func, printf_args, 2, "printf_call");
}

// forward decl
static struct codegen_val codegen_node(struct codegen *c, struct ast_node *root_node);

static struct codegen_val codegen_expr_node(struct codegen *c, struct ast_node *node) {
    // operates on children. so, first check node->value/node->children existence
    if (node->value == NULL || node->children == NULL)
        return codegen_err(c, node->value, "incorrectly formed codegen node");
    
    enum lex_type operator = node->value->type;

    // unary
    if (node->children->length == 1) {
        struct codegen_val operand = codegen_node(c, &node->children->list[0]);        
        if (operand.value == NULL)
            return operand;
        
        if (operator == LEX_PLUS)
            return operand;
        if (operator == LEX_MINUS) {
            LLVMValueRef res_val = (operand.type == LEX_F32 || operand.type == LEX_F64) 
                ? LLVMBuildFNeg(c->builder, operand.value, "fnegtmp")
                : LLVMBuildNeg(c->builder, operand.value, "inegtmp");
            return (struct codegen_val) {.value = res_val, .type = operand.type};
        }
        return codegen_err(c, node->value, "unsupported unary operator");
    }
    // binary
    if (node->children->length == 2) {
        struct codegen_val left_val = codegen_node(c, &node->children->list[0]);
        if (left_val.value == NULL) 
            return left_val;
        struct codegen_val right_val = codegen_node(c, &node->children->list[1]);
        if (right_val.value == NULL)
            return right_val;
        
        if (left_val.type != right_val.type)
            return codegen_err(c, node->value, "operand type mismatch");
        
        bool is_float = left_val.type == LEX_F32 || left_val.type == LEX_F64;
        LLVMValueRef res_val;
        
        switch (operator) {
            case LEX_PLUS:
                res_val = is_float ? LLVMBuildFAdd(c->builder, left_val.value, right_val.value, "faddtmp") : LLVMBuildAdd(c->builder, left_val.value, right_val.value, "iaddtmp");
                break;
            case LEX_MINUS:
                res_val = is_float ? LLVMBuildFSub(c->builder, left_val.value, right_val.value, "fsubtmp") : LLVMBuildSub(c->builder, left_val.value, right_val.value, "isubtmp");
                break;
            case LEX_STAR:
                res_val = is_float ? LLVMBuildFMul(c->builder, left_val.value, right_val.value, "fmultmp") : LLVMBuildMul(c->builder, left_val.value, right_val.value, "imultmp");
                break;
            case LEX_SLASH:
                res_val = is_float ? LLVMBuildFDiv(c->builder, left_val.value, right_val.value, "fdivtmp") : LLVMBuildSDiv(c->builder, left_val.value, right_val.value, "idivtmp");
                break;
            case LEX_PERCENT:
                res_val = is_float ? LLVMBuildFRem(c->builder, left_val.value, right_val.value, "fmodtmp") : LLVMBuildSRem(c->builder, left_val.value, right_val.value, "imodtmp");
                break;
            default:
                return codegen_err(c, node->value, "unsupported binary operator");
        }

        return (struct codegen_val) {.value = res_val, .type = left_val.type};
    }
    return codegen_err(c, node->value, "unsupported amount of operators");
}

static struct codegen_val codegen_build_literal(struct codegen *c, struct ast_node *node) {
    const struct lex_token *token = node->value;
    if (token == NULL || token->start == NULL)
        return codegen_err(c, token, "missing literal token"); 
    
    // copy str value
    char *buffer = malloc(token->length + 1);
    if (buffer == NULL)
        return codegen_err(c, token, "malloc err in codegen");

    memcpy(buffer, token->start, token->length);
    buffer[token->length] = '\0';

    char* end_ptr = NULL;
    errno = 0;

    // always take longest, consider long long (i64)
    if (token->type == LEX_INT) {
        long long parsed_int = strtoll(buffer, &end_ptr, 10); // base 10, duh!!
        const bool bad = (errno == ERANGE || end_ptr != buffer + token->length || parsed_int < INT32_MIN || parsed_int > INT32_MAX);
        free(buffer);
        if (bad)
            return codegen_err(c, token, "invalid or out-of-bounds i32 literal");
        
        LLVMValueRef val = LLVMConstInt(LLVMInt32TypeInContext(c->ctx), parsed_int, 0);
        return (struct codegen_val) {.value = val, .type = LEX_I32};
    }
    if (token->type == LEX_FLOAT) {
        double parsed_float = strtod(buffer, &end_ptr); // literally can't bounds check
        const bool bad = (errno == ERANGE || end_ptr != buffer + token->length);
        free(buffer);
        if (bad)
            return codegen_err(c, token, "invalid or out-of-bounds f64 literal");
        
        LLVMValueRef val = LLVMConstReal(LLVMDoubleTypeInContext(c->ctx), parsed_float);
        return (struct codegen_val) {.value = val, .type = LEX_F64};
    }

    free(buffer);
    return codegen_err(c, token, "unsupported literal token :(");
}

// this should switch based on the various ast_node root types.
// for example, consider AST_FUNC vs. AST_IF vs. AST_REP vs. ...
// note that AST_EXPR consider binary and unary cases, thus it does it inherently
static struct codegen_val codegen_node(struct codegen *c, struct ast_node *root_node) {
    switch (root_node->kind) {
        case AST_EXPR:
            return codegen_expr_node(c, root_node);
        case AST_LEAF:
            return codegen_build_literal(c, root_node);
    }
    return codegen_err(c, root_node->value, "unknown AST node kind");
}

bool codegen_module(struct ast_node_list *stmt_list, const char *file_name) {
    LLVMContextRef context = LLVMContextCreate();
    struct codegen c = {
        .ctx = context,
        .builder = LLVMCreateBuilderInContext(context),
        .module = LLVMModuleCreateWithNameInContext(file_name, context),
        .had_error = false,
        .printf_func = NULL,
        .printf_type = NULL,
        .i32_fmt = NULL,
        .i64_fmt = NULL,
        .f64_fmt = NULL,
    };
    
    // llvm func
    LLVMTypeRef i32_type = LLVMInt32TypeInContext(c.ctx);
    LLVMTypeRef main_type = LLVMFunctionType(i32_type, NULL, 0, 0);
    LLVMValueRef main_func = LLVMAddFunction(c.module, "main", main_type);
    LLVMBasicBlockRef main_entry = LLVMAppendBasicBlockInContext(c.ctx, main_func, "main_entry");
    LLVMPositionBuilderAtEnd(c.builder, main_entry);

    /*
    now, go through each given statement in the ast_node_list. the [current] functionality of elk states that
    code is compiled without the need for a 'main(...)' function of sorts (may not be safe lol, perhaps implement),
    so the code will simply output whatever is run globally.
    */
    for (size_t i = 0; i < stmt_list->length; i++) {
        struct codegen_val stmt_val = codegen_node(&c, &stmt_list->list[i]);
        if (stmt_val.value == NULL || c.had_error)
            break;
        emit_print(&c, stmt_val);
    }

    LLVMBuildRet(c.builder, LLVMConstInt(i32_type, 0, 0)); // 0 is for a successful run output

    char *error_msg = NULL;
    bool ok = !c.had_error;

    if (ok && LLVMVerifyModule(c.module, LLVMReturnStatusAction, &error_msg) != 0) {
        fprintf(stderr, "LLVM module verification failure: %s\n", error_msg);
        ok = false;
    }
    LLVMDisposeMessage(error_msg);
    error_msg = NULL;
    if (ok && LLVMPrintModuleToFile(c.module, "output.ll", &error_msg) != 0) {
        fprintf(stderr, "LLVM print module failure: %s\n", error_msg);
        LLVMDisposeMessage(error_msg);
        ok = false;
    }

    LLVMDisposeBuilder(c.builder);
    LLVMDisposeModule(c.module);
    LLVMContextDispose(c.ctx);

    return ok;
}