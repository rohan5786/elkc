#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>

#include "lex.h"

#define MIN_LIST_CAPACITY 8192

static void append_token(struct lex_token_list *token_list, struct lex_token token) {
    if (token_list->length == token_list->capacity) {
        size_t new_capacity = token_list->capacity == 0 ? MIN_LIST_CAPACITY : 2 * token_list->capacity;
        struct lex_token *new_list = realloc(token_list->list, new_capacity * sizeof(struct lex_token));
        if (new_list == NULL) {
            fprintf(stderr, "err: realloc failure in token list\n");
            free(token_list->list);
            exit(EXIT_FAILURE);
        }

        token_list->list = new_list;
        token_list->capacity = new_capacity;
    }
    token_list->list[token_list->length++] = token;
}

static struct lex_token make_token(enum lex_type token_type, const char *start_char, const char *cur_char, const char **current_ptr, int cur_line) {
    *current_ptr = cur_char;
    return (struct lex_token) { 
        .type = token_type,
        .start =  start_char,
        .length = (size_t) (cur_char - start_char),
        .line = cur_line
    };
}

static void whitespace(const char **cur_char, int* line) {
    while (1) {
        switch (**cur_char) {
            case ' ':
            case '\r':
            case '\v':
            case '\f':
            case '\t':
                (*cur_char)++;
                break;
            case '\n':
                (*line)++;
                (*cur_char)++;
                break;
            default:
                return;
        }
    }
}

static bool match(const char **current, char expected) {
    if (**current != expected)
        return false;
    (*current)++; // moves past the expected to the next new char
    return true;
}

static bool is_keyword(const char *start, size_t len, const char *kw) {
    return strlen(kw) == len && memcmp(start, kw, len) == 0;
}

static struct lex_token choose_identifier_token(const char *start_char, const char *cur_char, const char **current_ptr, int line) {
    size_t len = (size_t)(cur_char - start_char);

    if (is_keyword(start_char, len, "if"))   return make_token(LEX_IF, start_char, cur_char, current_ptr, line);
    if (is_keyword(start_char, len, "else")) return make_token(LEX_ELSE, start_char, cur_char, current_ptr, line);
    if (is_keyword(start_char, len, "rep"))  return make_token(LEX_REP, start_char, cur_char, current_ptr, line);
    if (is_keyword(start_char, len, "ret")) return make_token(LEX_RET, start_char, cur_char, current_ptr, line);
    if (is_keyword(start_char, len, "void")) return make_token(LEX_VOID, start_char, cur_char, current_ptr, line);

    if (is_keyword(start_char, len, "i8"))   return make_token(LEX_I8, start_char, cur_char, current_ptr, line);
    if (is_keyword(start_char, len, "i16"))  return make_token(LEX_I16, start_char, cur_char, current_ptr, line);
    if (is_keyword(start_char, len, "i32"))  return make_token(LEX_I32, start_char, cur_char, current_ptr, line);
    if (is_keyword(start_char, len, "i64"))  return make_token(LEX_I64, start_char, cur_char, current_ptr, line);

    if (is_keyword(start_char, len, "f32"))  return make_token(LEX_F32, start_char, cur_char, current_ptr, line);
    if (is_keyword(start_char, len, "f64"))  return make_token(LEX_F64, start_char, cur_char, current_ptr, line);
    
    if (is_keyword(start_char, len, "str"))  return make_token(LEX_STR_TYPE, start_char, cur_char, current_ptr, line);

    return make_token(LEX_IDENTIFIER, start_char, cur_char, current_ptr, line);
}

static struct lex_token lex_str(const char *start, const char *current, const char **current_ptr, int line) {
    while (*current != '"' && *current != '\n' && *current != '\0') {
        // edge case so that \" doesn't close the str but \\" works
        if (*current == '\\' && current[1] != '\0' && current[1] != '\n')
            current++;
        current++;
    }

    // for the \n \0 case
    if (*current != '"') {
        *current_ptr = current;
        const char *err_msg = "unterminated string literal";
        return (struct lex_token) {
            .type = LEX_ERROR,
            .start = err_msg,
            .length = strlen(err_msg),
            .line = line,
        };
    }

    current++; // consumabl
    return make_token(LEX_STR_LIT, start, current, current_ptr, line);
}

static struct lex_token scan_token(const char **current_ptr, int* line) {
    const char *current = *current_ptr;
    whitespace(&current, line); // handle whitespace
    const char *start = current; // next token

    // safe EOF case
    if (*current == '\0')
        return make_token(LEX_EOF, start, current, current_ptr, *line);

    const char c = *(current++);
    // identifier, allow leading underscores
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_') {
        while (
            (*current >= 'A' && *current <= 'Z') || 
            (*current >= 'a' && *current <= 'z') || 
            (*current >= '0' && *current <= '9') ||
            *current == '_') {
            current++;
        }
        
        // make, return token
        return choose_identifier_token(start, current, current_ptr, *line);
        // return make_token(LEX_IDENTIFIER, start, current, current_ptr, *line);
    }

    // number
    if (c >= '0' && c <= '9') {
        while (*current >= '0' && *current <= '9')
            current++;
        
        // in case of a decimal
        if (*current == '.' && (*(current + 1) >= '0' && *(current + 1) <= '9')) {
            current++;
            while (*current >= '0' && *current <= '9')
                current++;
            
            // make, return token
            return make_token(LEX_FLOAT, start, current, current_ptr, *line);
        }
        
        // make, return token
        return make_token(LEX_INT, start, current, current_ptr, *line);
    }
    
    switch (c) {
        case '(':
            return make_token(LEX_LEFT_PAREN, start, current, current_ptr, *line);
        case ')':
            return make_token(LEX_RIGHT_PAREN, start, current, current_ptr, *line);
        case '[':
            return make_token(LEX_LEFT_BRACKET, start, current, current_ptr, *line);
        case ']':
            return make_token(LEX_RIGHT_BRACKET, start, current, current_ptr, *line);
        case '{':
            return make_token(LEX_LEFT_BRACE, start, current, current_ptr, *line);
        case '}':
            return make_token(LEX_RIGHT_BRACE, start, current, current_ptr, *line);
        case ';':
            return make_token(LEX_SEMICOLON, start, current, current_ptr, *line);
        case ',':
            return make_token(LEX_COMMA, start, current, current_ptr, *line);
        case '.':
            return make_token(LEX_DOT, start, current, current_ptr, *line);
        case '-':
            return make_token(LEX_MINUS, start, current, current_ptr, *line);
        case '+':
            return make_token(LEX_PLUS, start, current, current_ptr, *line);
        case '/':
            return make_token(LEX_SLASH, start, current, current_ptr, *line);
        case '*':
            return make_token(LEX_STAR, start, current, current_ptr, *line);
        case '!':
            return make_token((match(&current, '=') ? LEX_BANG_EQUAL : LEX_BANG), start, current + (*current == '='), current_ptr, *line);
        case '=':
            return make_token((match(&current, '=') ? LEX_EQUAL_EQUAL : LEX_EQUAL), start, current + (*current == '='), current_ptr, *line);
        case '<':
            return make_token((match(&current, '=') ? LEX_LESS_EQUAL : LEX_LESS), start, current + (*current == '='), current_ptr, *line);
        case '>':
            return make_token((match(&current, '=') ? LEX_GREATER_EQUAL : LEX_GREATER), start, current + (*current == '='), current_ptr, *line);
        case '&':
            return make_token((match(&current, '&') ? LEX_AND_AND : LEX_AND), start, current + (*current == '&'), current_ptr, *line);
        case '|':
            return make_token((match(&current, '|') ? LEX_OR_OR : LEX_OR), start, current + (*current == '|'), current_ptr, *line);
        case '^':
            return make_token(LEX_XOR, start, current, current_ptr, *line);
        case '%':
            return make_token(LEX_PERCENT, start, current, current_ptr, *line);
        case '"':
            return lex_str(start, current, current_ptr, *line);
    }

    // error token
    return make_token(LEX_ERROR, start, current, current_ptr, *line);
}

struct lex_token_list scan_token_list(const char *source) {
    // in replacement for a 'lexer struct'
    const char *current = source;
    int line = 1;
    struct lex_token_list token_list = { .list = NULL, .capacity = 0, .length = 0 }; 

    // scan the list
    while (1) {
        struct lex_token cur_token = scan_token(&current, &line);
        append_token(&token_list, cur_token);
        if (cur_token.type == LEX_EOF) {
            break;
        }
    }
    return token_list;
}

static const char *lex_type_to_str(enum lex_type type);
void dump_token_list(const struct lex_token_list *token_list) {
    for (size_t i = 0; i < token_list->length; i++) {
        struct lex_token cur_token = token_list->list[i];
        printf("[ %15s | %15.*s | %15d ]\n", lex_type_to_str(cur_token.type), (int) (cur_token.length), cur_token.start, cur_token.line);
    }
}

void free_token_list(struct lex_token_list *token_list) {
    free(token_list->list);
    token_list->list = NULL;
    token_list->capacity = 0;
    token_list->length = 0;
}

static const char *lex_type_to_str(enum lex_type type) {
    switch (type) {
        case LEX_LEFT_PAREN: return "LEX_LEFT_PAREN";
        case LEX_RIGHT_PAREN: return "LEX_RIGHT_PAREN";
        case LEX_LEFT_BRACE: return "LEX_LEFT_BRACE";
        case LEX_RIGHT_BRACE: return "LEX_RIGHT_BRACE";
        case LEX_LEFT_BRACKET: return "LEX_LEFT_BRACKET";
        case LEX_RIGHT_BRACKET: return "LEX_RIGHT_BRACKET";
        case LEX_COMMA: return "LEX_COMMA";
        case LEX_DOT: return "LEX_DOT";
        case LEX_MINUS: return "LEX_MINUS";
        case LEX_PLUS: return "LEX_PLUS";
        case LEX_SEMICOLON: return "LEX_SEMICOLON";
        case LEX_SLASH: return "LEX_SLASH";
        case LEX_STAR: return "LEX_STAR";
        case LEX_PERCENT: return "LEX_PERCENT";

        // [1|2] character tokens
        case LEX_BANG: return "LEX_BANG";
        case LEX_BANG_EQUAL: return "LEX_BANG_EQUAL";
        case LEX_EQUAL: return "LEX_EQUAL";
        case LEX_EQUAL_EQUAL: return "LEX_EQUAL_EQUAL";
        case LEX_GREATER: return "LEX_GREATER";
        case LEX_GREATER_EQUAL: return "LEX_GREATER_EQUAL";
        case LEX_LESS: return "LEX_LESS";
        case LEX_LESS_EQUAL: return "LEX_LESS_EQUAL";
        case LEX_AND_AND: return "LEX_AND_AND";
        case LEX_AND: return "LEX_AND";
        case LEX_OR_OR: return "LEX_OR_OR";
        case LEX_OR: return "LEX_OR";
        case LEX_XOR: return "LEX_XOR";

        // keywords
        case LEX_IF: return "LEX_IF";
        case LEX_ELSE: return "LEX_ELSE";
        case LEX_REP: return "LEX_REP";
        case LEX_I8: return "LEX_I8";
        case LEX_I16: return "LEX_I16";
        case LEX_I32: return "LEX_I32";
        case LEX_I64: return "LEX_I64";
        case LEX_F32: return "LEX_F32";
        case LEX_F64: return "LEX_F64";
        case LEX_STR_TYPE: return "LEX_STR_TYPE";

        // identifiers & literals
        case LEX_IDENTIFIER: return "LEX_IDENTIFIER";
        case LEX_STR_LIT: return "LEX_STR_LIT";
        case LEX_INT: return "LEX_INT";
        case LEX_FLOAT: return "LEX_FLOAT";

        case LEX_VOID: return "LEX_VOID";
        case LEX_RET: return "LEX_RET";
        case LEX_ERROR: return "LEX_ERROR";
        case LEX_EOF: return "LEX_EOF";
    }
    return "LEX_UNKNOWN";
}