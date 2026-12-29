// header for lexer. 
// notes on choices: lex_token is a struct > union with sep. components because of clean management and composition

#ifndef LEX_H
#define LEX_H

#include <stddef.h>

enum lex_type {
    // single-character tokens
    LEX_LEFT_PAREN, LEX_RIGHT_PAREN,
    LEX_LEFT_BRACE, LEX_RIGHT_BRACE,
    LEX_LEFT_BRACKET, LEX_RIGHT_BRACKET,
    LEX_COMMA, LEX_DOT, LEX_MINUS, LEX_PLUS,
    LEX_SEMICOLON, LEX_SLASH, LEX_STAR, LEX_PERCENT,
    
    // [1|2] character tokens
    LEX_BANG, LEX_BANG_EQUAL,
    LEX_EQUAL, LEX_EQUAL_EQUAL,
    LEX_GREATER, LEX_GREATER_EQUAL,
    LEX_LESS, LEX_LESS_EQUAL,
    LEX_AND_AND, LEX_AND,
    LEX_OR_OR, LEX_OR,
    LEX_XOR,

    // keywords
    LEX_IF, LEX_ELSE, LEX_REP,

    // identifier [30, 36]
    LEX_I8, LEX_I16, LEX_I32, LEX_I64,
    LEX_F32, LEX_F64,
    LEX_STR_TYPE,
    LEX_IDENTIFIER,

    // literal
    LEX_INT, LEX_FLOAT, LEX_STR_LIT, // note that LEX_IDENTIFIER also works here b/c of how the lexer works

    LEX_VOID, LEX_RET, LEX_ERROR, LEX_EOF,
};

struct lex_token {
    enum lex_type type;
    const char *start;
    size_t length;
    int line;
};

struct lex_token_list {
    struct lex_token* list;
    size_t capacity;
    size_t length;
};

// defined functions (short)
struct lex_token_list scan_token_list(const char *source);
void dump_token_list(const struct lex_token_list *token_list); // runs scan_token_list() and prints all of it
void free_token_list(struct lex_token_list *token_list);

#endif