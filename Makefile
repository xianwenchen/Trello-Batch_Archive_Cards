# Trello Batch Archive Cards

CC          ?= cc
PKG_CONFIG  ?= pkg-config
TARGET      := Trello-Batch_Archive_Cards
SOURCES     := $(TARGET).c
OBJECTS     := $(SOURCES:.c=.o)
PACKAGES    := libcurl json-c

# Build a separate, non-sanitized executable for Valgrind.
# Valgrind and AddressSanitizer should be run separately.
VALGRIND_TARGET := $(TARGET)-valgrind

# pkg-config supplies include paths and libraries for libcurl and json-c.
CPPFLAGS    += $(shell $(PKG_CONFIG) --cflags $(PACKAGES))
LDLIBS      += $(shell $(PKG_CONFIG) --libs $(PACKAGES))

# Optimisation and debug symbols.
CFLAGS      ?= -O1 -g

# Strict diagnostics. -Werror makes every enabled warning a build failure.
STRICT_CFLAGS := \
    -std=c11 \
    -Wall \
    -Wextra \
    -Wpedantic \
    -Werror \
    -Wconversion \
    -Wsign-conversion \
    -Wshadow \
    -Wstrict-prototypes \
    -Wmissing-prototypes \
    -Wformat=2 \
    -Wundef \
    -Wcast-qual \
    -Wwrite-strings \
    -Wswitch-enum \
    -Wnull-dereference \
    -Wdouble-promotion \
    -Wvla \
    -Wold-style-definition \
    -Wredundant-decls \
    -Wnested-externs \
    -fno-common \
    -fstack-protector-strong

# Runtime instrumentation for the normal build.
# These flags must be used at both compile and link time.
SANITIZER_FLAGS  := -fsanitize=address,undefined
SANITIZER_CFLAGS := $(SANITIZER_FLAGS) -fno-omit-frame-pointer

# GCC static analyser.
ANALYZER_FLAGS ?= -fanalyzer

.PHONY: all clean check run

all: $(TARGET)

# Normal executable: AddressSanitizer + UndefinedBehaviorSanitizer.
$(TARGET): $(OBJECTS)
	$(CC) $(LDFLAGS) $(SANITIZER_FLAGS) -o $@ $(OBJECTS) $(LDLIBS)

%.o: %.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(STRICT_CFLAGS) $(SANITIZER_CFLAGS) $(ANALYZER_FLAGS) -c -o $@ $<

# Syntax/static-analysis check without linking.
check: $(SOURCES)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(STRICT_CFLAGS) $(SANITIZER_CFLAGS) $(ANALYZER_FLAGS) -fsyntax-only $(SOURCES)

# Build a separate executable WITHOUT sanitizers for Valgrind.
# Running an ASan-instrumented binary under Valgrind can cause conflicts.
$(VALGRIND_TARGET): $(SOURCES)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(STRICT_CFLAGS) $(ANALYZER_FLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

# Run the application under Valgrind.
run: $(VALGRIND_TARGET)
	valgrind \
	    --leak-check=full \
	    --show-leak-kinds=all \
	    --track-origins=yes \
	    --error-exitcode=1 \
	    ./$(VALGRIND_TARGET)

clean:
	rm -f $(TARGET) $(VALGRIND_TARGET) $(OBJECTS)
