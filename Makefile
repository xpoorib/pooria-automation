# POORIA Automation: links the pinned, unmodified POORIA compiler/VM with the
# automation runtime and embeds modules/*.pooria next to the standard library.
CC      ?= gcc
PYTHON  ?= python3
CFLAGS  ?= -O2 -g
VERSION := $(shell cat VERSION)
POR     := third_party/pooria-language
B       := build
UNAME   := $(shell uname -s 2>/dev/null)
STD     := -std=c11 -I$(POR)/src -Iruntime -DPA_VERSION=\"$(VERSION)\"
LIBS    := -lm

ifneq (,$(filter Windows_NT,$(OS))$(findstring _NT,$(UNAME)))
EXE  := .exe
LIBS += -static -Wl,--stack,33554432 -lws2_32 -lgdi32 -luser32 -lshell32 -ladvapi32 -lpsapi
else ifeq ($(UNAME),Darwin)
LIBS += -framework ApplicationServices -framework Carbon -framework CoreFoundation
else
LIBS += -ldl
endif

BIN  := pooria-automation$(EXE)
CORE := common source lexer type parser sema codegen lower bc format verify value gc vm compile disasm cmd_test fmt net binio \
        repl fs sha256 json semver manifest lockfile zip http registry resolver pkgman publish cmd_pkg natives cli stdlib_gen
RT   := pa_core pa_guard pa_proc pa_png pa_desktop_win pa_desktop_x11 pa_desktop_mac
OBJ  := $(CORE:%=$(B)/por_%.o) $(RT:%=$(B)/%.o) $(B)/main.o
STAMP := $(POR)/.fetched
AI    := third_party/pooria-ai

.PHONY: all docs test check fmt-check asan clean install
all: $(BIN)

$(STAMP): scripts/fetch-pooria.py
	$(PYTHON) scripts/fetch-pooria.py language
	@touch $@
$(AI)/.fetched: scripts/fetch-pooria.py
	$(PYTHON) scripts/fetch-pooria.py ai
	@touch $@

$(B)/stdlib_gen.c: $(STAMP) $(AI)/.fetched $(wildcard modules/*.pooria) visual/editor.html scripts/embed-page.py
	@rm -rf $(B)/lib && mkdir -p $(B)/lib
	@cp $(POR)/lib/*.pooria $(AI)/src/AI.pooria modules/*.pooria $(B)/lib/
	$(PYTHON) scripts/embed-page.py visual/editor.html $(B)/lib/VisualPage.pooria
	$(PYTHON) $(POR)/tools/embed.py $(B)/lib $@

$(B)/por_stdlib_gen.o: $(B)/stdlib_gen.c
	$(CC) $(CFLAGS) -w $(STD) -c $< -o $@
$(B)/por_natives.o: FLAGS := -Dnative_find=por_core_native_find
$(B)/por_cli.o: FLAGS := -Dmain=por_cli_main
$(B)/por_%.o: $(STAMP)
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -w $(STD) $(FLAGS) -c $(POR)/src/$*.c -o $@
$(B)/%.o: runtime/%.c runtime/pa.h VERSION $(STAMP)
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -Wall -Wextra $(STD) -c $< -o $@
$(B)/main.o: cli/main.c runtime/pa.h VERSION $(STAMP)
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -Wall -Wextra $(STD) -c $< -o $@

$(BIN): $(OBJ)
	$(CC) $(CFLAGS) -o $@ $(OBJ) $(LIBS) $(LDFLAGS)

check: $(BIN)
	@for f in modules/*.pooria examples/*/*.pooria; do ./$(BIN) check $$f >/dev/null || exit 1; done; echo "all modules and examples compile"

docs:
	$(PYTHON) scripts/gen-api.py

fmt-check: $(BIN)
	$(PYTHON) scripts/gen-api.py --check
	./$(BIN) fmt --check modules examples tests 

test: $(BIN)
	$(PYTHON) tests/run.py

asan:
	$(MAKE) clean
	$(MAKE) CFLAGS="-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer"
	ASAN_OPTIONS=detect_leaks=0 $(PYTHON) tests/run.py
	$(MAKE) clean

install: $(BIN)
	install -d $(DESTDIR)$(or $(PREFIX),/usr/local)/bin
	install -m 755 $(BIN) $(DESTDIR)$(or $(PREFIX),/usr/local)/bin/

clean:
	rm -rf $(B) $(BIN)
