CLANG ?= clang
CC ?= cc
LLVM_CONFIG ?= llvm-config
TARGET := elkc
OUT_DIR ?= bin

SRCS := $(wildcard src/*.c)
OBJS := $(SRCS:.c=.o)
DEPS := $(OBJS:.o=.d)

CFLAGS := -std=c17 -O3 -g -Wall -Wextra -MMD -MP $(shell $(LLVM_CONFIG) --cflags)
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

.PHONY: all build compile run clean

all: build

# make build --> only builds ./elkc
build: $(TARGET)

# make compile file=test/example.elk --> ./bin/example
# make compile file=test/example.elk out=math --> ./bin/math

compile: build
	@mkdir -p "$(OUT_DIR)"
	@./$(TARGET) "$(file)"
	@$(CLANG) -Wno-override-module output.ll -o "$(OUT_DIR)/$(out)"

# make run file=test/example.elk --> compiles and runs ./bin/example
run: compile
	@./"$(OUT_DIR)/$(out)"

$(TARGET): $(OBJS)
	$(CC) $(LDFLAGS) $(OBJS) $(LDLIBS) -o $@

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

-include $(DEPS)

clean:
	rm -f $(TARGET) $(OBJS) $(DEPS) output.ll
	rm -rf $(OUT_DIR)