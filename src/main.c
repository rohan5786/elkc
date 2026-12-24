#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "lex.h"
#include "ast.h"
#include "parse.h"
#include "codegen.h"

const char *read_file(const char *path) {
    FILE *file = fopen(path, "rb"); // read binary
    if (file == NULL) {
        fprintf(stderr, "err: could not read file '%s'\n", path);
        exit(EXIT_FAILURE);
    }

    if (fseek(file, 0, SEEK_END) != 0) {
        fprintf(stderr, "err: could not seek file '%s'\n", path);
        exit(EXIT_FAILURE);
    }

    long file_size = ftell(file);
    if (file_size < 0) {
        fprintf(stderr, "err: coud not determine size of file '%s'\n", path);
        exit(EXIT_FAILURE);
    }
    rewind(file); // back to beginning

    char *source = malloc((size_t) (file_size) + 1);
    if (source == NULL) {
        fprintf(stderr, "err: malloc failure in reading file '%s'\n", path);
        exit(EXIT_FAILURE);
    }

    size_t bytes_read = fread(source, 1, (size_t) (file_size), file);
    if (bytes_read < (size_t) (file_size) && ferror(file)) {
        fprintf(stderr, "err: failure in reading file '%s'\n", path);
        exit(EXIT_FAILURE);
    }

    source[bytes_read] = '\0';
    
    fclose(file);
    return source;
}

int main(int argc, char *argv[]) {
    if (argc != 2 && argc != 3) {
        fprintf(stderr, "err: exactly 1 or 2 args required\n");
        return EXIT_FAILURE;
    }

    const char *source = read_file(argv[1]);

    // IMPORTANT: note: the lex_token_list ptrs are referenced in ast, so free memory by LIFO
    if (argc == 3) {
        const char *option = argv[2];
        if (strcmp(option, "--dump-tokens") == 0) {
            struct lex_token_list token_list = (const struct lex_token_list) scan_token_list(source);

            // dump tokens first
            dump_token_list(&token_list);
            printf("\n\n");

            // dump ast node list second
            struct ast_node_list *ast = parse(&token_list);

            if (ast == NULL) {
                free_ast_list(ast);
                free_token_list(&token_list);
                free((void *) source);

                return 1;
            }

            dump_ast_node_list(ast);

            bool codegen_ok = codegen_module(ast, argv[1]);

            free_ast_list(ast);
            free_token_list(&token_list);
            free((void *) source);

            return codegen_ok ? EXIT_SUCCESS : EXIT_FAILURE;  
        }
        fprintf(stderr, "err: unknown option '%s' (expected '--dump-tokens')\n", argv[2]);
        return 1;
    }
    // guaranteed argc = 2
    // no need to check memory, it is not a pointer
    struct lex_token_list token_list = (const struct lex_token_list) scan_token_list(source); 
    struct ast_node_list *ast = parse(&token_list);
    if (ast == NULL) {
        free_ast_list(ast);
        free_token_list(&token_list);
        free((void *) source);
        return 1;
    }
    bool codegen_ok = codegen_module(ast, argv[1]);

    free_ast_list(ast);
    free_token_list(&token_list);
    free((void *) source);

    return codegen_ok ? EXIT_SUCCESS : EXIT_FAILURE;
}