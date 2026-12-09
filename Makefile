# Trello card archiver

CC          ?= cc
PKG_CONFIG  ?= pkg-config
TARGET      := Trello-Batch_Archive_Cards
SOURCES     := $(TARGET).c
OBJECTS     := $(SOURCES:.c=.o)
PACKAGES    := libcurl json-c

# pkg-config supplies the include paths and libraries for libcurl and json-c.
CPPFLAGS    += $(shell $(PKG_CONFIG) --cflags $(PACKAGES))
LDLIBS      += $(shell $(PKG_CONFIG) --libs $(PACKAGES))

# Optimisation and debug symbols.
CFLAGS      ?= -O2 -g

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

# GCC static analyser. Override with ANALYZER_FLAGS= when using a compiler
# that does not support -fanalyzer (for example, some Clang versions).
ANALYZER_FLAGS ?= -fanalyzer

.PHONY: all clean check

all: $(TARGET)

$(TARGET): $(OBJECTS)
	$(CC) $(LDFLAGS) -o $@ $(OBJECTS) $(LDLIBS)

%.o: %.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(STRICT_CFLAGS) $(ANALYZER_FLAGS) -c -o $@ $<

check: $(SOURCES)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(STRICT_CFLAGS) $(ANALYZER_FLAGS) -fsyntax-only $(SOURCES)

clean:
	rm -f $(TARGET) $(OBJECTS)
