// header for parse.c.
/*
notes on errors: there are a variety of err statements to handle. here is the 'list':
    lexical err = misspellings of words...missing quotes...; 
    synctatic = misplaced semicolons, braces, etc.;
    semantic err = type mismatching, returning with a void func, ...;
    logical err = incorrect reasoning/operator/etc.

moreover, there is the [option|choice] to quit immediately upon error, or to list all errors then quit.
choice: list all errors then quit (most helpful)

there is also the [strictly] option to try phrase-level replacement/error recovery. note that 'global recovery' is the finality.
*/

#ifndef PARSE_H
#define PARSE_H

#include "lex.h"
#include "ast.h"

#include <stdbool.h>

struct parser {
    const struct lex_token_list *list;
    size_t pos;
    bool had_error;
};

// this is the main 'function'. functionality is:
// source code --> lex_token_list --> ast_node_list for all statements --> codegen generates LLVM IR
struct ast_node_list *parse(const struct lex_token_list *token_list);

#endif