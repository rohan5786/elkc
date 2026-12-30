#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdbool.h>
#include <sys/stat.h>
#include <errno.h>

#include "lex.h"
#include "ast.h"
#include "parse.h"
#include "codegen.h"

const char *read_file(const char *path) {
    FILE *file = fopen(path, "rb");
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
        fprintf(stderr, "err: could not determine size of file '%s'\n", path);
        exit(EXIT_FAILURE);
    }
    rewind(file);

    char *source = malloc((size_t)file_size + 1);
    if (source == NULL) {
        fprintf(stderr, "err: malloc failure in reading file '%s'\n", path);
        exit(EXIT_FAILURE);
    }

    size_t bytes_read = fread(source, 1, (size_t)file_size, file);
    if (bytes_read < (size_t)file_size && ferror(file)) {
        fprintf(stderr, "err: failure in reading file '%s'\n", path);
        exit(EXIT_FAILURE);
    }

    source[bytes_read] = '\0';
    fclose(file);
    return source;
}

// extract "example" from "path/to/example.elk" and build "./bin/example"
static bool compile_ir_to_binary(const char *input_path) {
    if (mkdir("bin", 0755) != 0 && errno != EEXIST) {
        perror("err: failed to create bin directory");
        return false;
    }

    const char *base = strrchr(input_path, '/');
    base = (base != NULL) ? base + 1 : input_path;

    const char *dot = strrchr(base, '.');
    size_t name_len = (dot != NULL && dot > base) ? (size_t)(dot - base) : strlen(base);

    // clang command: clang -Wno-override-module output.ll -o bin/<name>
    char cmd[1024];
    int written = snprintf(cmd, sizeof(cmd), "clang -Wno-override-module output.ll -o bin/%.*s", (int)name_len, base);
    if (written < 0 || (size_t)written >= sizeof(cmd)) {
        fprintf(stderr, "err: output path too long\n");
        return false;
    }

    int status = system(cmd);
    if (status != 0) {
        fprintf(stderr, "err: clang failed to compile output.ll\n");
        return false;
    }

    return true;
}

int main(int argc, char *argv[]) {
    if (argc != 2 && argc != 3) {
        fprintf(stderr, "usage: %s <file.elk> [--dump]\n", argv[0]);
        return EXIT_FAILURE;
    }

    bool dump = false;
    if (argc == 3) {
        if (strcmp(argv[2], "--dump") == 0) {
            dump = true;
        } else {
            fprintf(stderr, "err: unknown option '%s' (expected '--dump')\n", argv[2]);
            return EXIT_FAILURE;
        }
    }

    const char *source = read_file(argv[1]);
    struct lex_token_list token_list = scan_token_list(source);

    if (dump) {
        dump_token_list(&token_list);
        printf("\n\n");
    }

    struct ast_node_list *ast = parse(&token_list);
    if (ast == NULL) {
        free_token_list(&token_list);
        free((void *)source);
        return EXIT_FAILURE;
    }

    if (dump) {
        dump_ast_node_list(ast);
    }

    bool codegen_ok = codegen_module(ast, argv[1]);
    if (codegen_ok) {
        codegen_ok = compile_ir_to_binary(argv[1]);
    }

    free_ast_list(ast);
    free_token_list(&token_list);
    free((void *)source);

    return codegen_ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
