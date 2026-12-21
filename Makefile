CLANG ?= clang
CC ?= cc
LLVM_CONFIG ?= llvm-config
TARGET := elkc
OUT_DIR ?= bin

SRCS := src/main.c src/lex.c src/ast.c src/parse.c src/codegen.c
OBJS := $(SRCS:.c=.o)
DEPS := $(OBJS:.o=.d)

CFLAGS := -std=c17 -g -Wall -Wextra -MMD -MP $(shell $(LLVM_CONFIG) --cflags)
LDFLAGS := $(shell $(LLVM_CONFIG) --ldflags)
LDLIBS := $(shell $(LLVM_CONFIG) --libs core analysis --system-libs)

ifeq ($(SAN),1)
CFLAGS += -fsanitize=address,undefined
LDFLAGS += -fsanitize=address,undefined
endif

ifeq ($(WERROR),1)
CFLAGS += -Werror
endif

file ?=
out ?= $(basename $(notdir $(file)))

.PHONY: all build run clean

all: $(TARGET)

# make build file=test/example.elk --> ./bin/example
# make build file=test/example.elk out=math --> ./bin/math
# make run   file=test/example.elk --> builds and runs ./bin/example
build: $(TARGET)
	@mkdir -p "$(OUT_DIR)"
	@./$(TARGET) "$(file)"
	@$(CLANG) -Wno-override-module output.ll -o "$(OUT_DIR)/$(out)"

run: build
	@./"$(OUT_DIR)/$(out)"

$(TARGET): $(OBJS)
	$(CC) $(LDFLAGS) $(OBJS) $(LDLIBS) -o $@

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

-include $(DEPS)

clean:
	rm -f $(TARGET) $(OBJS) $(DEPS) output.ll
	rm -rf $(OUT_DIR)