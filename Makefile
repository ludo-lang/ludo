# The C bootstrap's build (#131).
#
# ADR-0020 calls zig cc a build-time dependency that can be swapped, not a
# codebase we are married to, so CC must stay a one-variable change. `CC ?=`
# does not achieve that: make defines CC=cc as a built-in, so ?= never fires
# and the toolchain silently becomes the host cc. Overriding only the built-in
# keeps `make CC=clang` (and CC from the environment) working while making
# zig cc the actual default.
ifeq ($(origin CC),default)
CC = zig cc
endif

BUILD ?= build

STD = -std=c11
WARNINGS = -Wall -Wextra -Werror -Wswitch-enum -Wconversion -Wshadow -Wvla \
           -Wstrict-prototypes
OPT ?= -O1 -g
SAN = -fsanitize=address,undefined -fno-sanitize-recover=all \
      -fno-omit-frame-pointer -DLUDO_ARENA_POISON
EXTRA ?=

INCLUDES = -Isrc -Isrc/frontend/include -Isrc/interp/include -Isrc/compiler/include
ALL_CFLAGS = $(STD) $(WARNINGS) $(OPT) $(INCLUDES) $(EXTRA) $(CFLAGS)
# fmod and fmodf: float % (ch2 16.2) evaluated at the operand's own width.
LDLIBS = -lm

# platform/, the SDL3 host, is not among these: it needs SDL's headers, and
# everything built from these lists must build without them (#150).
FRONTEND_SRC = src/frontend/frontend.c src/frontend/lexer.c src/frontend/arena.c \
               src/frontend/parser.c src/frontend/ast.c src/frontend/diagnostic.c \
               src/frontend/facades.c src/frontend/literal.c src/frontend/modules.c \
               src/frontend/integer.c $(CHECKER_SRC)
# The checker, a file for each subject; checker.h says which.
CHECKER_SRC = src/frontend/check.c src/frontend/check_decl.c src/frontend/check_const.c \
              src/frontend/check_stmt.c src/frontend/check_match.c src/frontend/check_expr.c \
              src/frontend/check_operators.c src/frontend/check_literals.c \
              src/frontend/check_calls.c src/frontend/check_containers.c \
              src/frontend/check_generics.c src/frontend/check_type_expr.c \
              src/frontend/check_views.c src/frontend/check_moves.c src/frontend/check_types.c \
              src/frontend/check_names.c src/frontend/check_report.c \
              src/frontend/check_pending.c \
              src/frontend/check_early.c \
              src/frontend/instance_types.c
INTERP_SRC = src/interp/interp.c src/interp/stub_host.c src/interp/eval.c src/interp/text.c \
             src/interp/coverage.c src/interp/fault.c src/interp/voice.c src/interp/slice.c src/interp/camera.c src/interp/target.c \
             src/interp/made_image.c src/interp/pixels.c \
             src/interp/stack.c
# The keeper compiler (ADR-0071): lower.h and x64.h say which file has what. Apart from LIB_SRC,
# because the web build interprets only.
COMPILER_SRC = src/compiler/run.c src/compiler/ir.c src/compiler/print.c src/compiler/text_out.c \
               src/compiler/lower.c src/compiler/lower_layout.c src/compiler/lower_stmt.c \
               src/compiler/lower_absence.c src/compiler/lower_loops.c src/compiler/lower_enums.c src/compiler/lower_declared.c src/compiler/lower_aggregate.c \
               src/compiler/lower_places.c \
               src/compiler/lower_expr.c src/compiler/lower_numbers.c src/compiler/lower_calls.c \
               src/compiler/lower_facade.c src/compiler/lower_refuse.c \
               src/compiler/lower_lists.c src/compiler/lower_text.c src/compiler/lower_owned.c \
               src/compiler/lower_shapes.c src/compiler/carry.c \
               src/compiler/x64.c src/compiler/x64_frames.c src/compiler/x64_encode.c src/compiler/x64_memory.c \
               src/compiler/x64_numbers.c src/compiler/x64_calls.c src/compiler/code_memory.c \
               src/compiler/support.c src/compiler/support_numbers.c src/compiler/support_host.c \
               src/compiler/support_text.c src/compiler/persist.c src/compiler/rooms.c src/compiler/heap.c \
               src/driver/engine_compiled.c
COMPILER_HEADERS = $(wildcard src/compiler/*.h) $(wildcard src/compiler/include/*.h)
DRIVER_SRC = src/driver/main.c src/driver/bindings.c src/driver/engine.c src/driver/load.c \
             src/driver/report.c
# `ludo FILE.ludo` needs the SDL3 host. The CLI most targets build has this in the
# runner's place, and `make play` builds the one that plays.
HEADLESS_SRC = src/driver/run_headless.c
RUNNER_SRC = src/driver/run.c src/driver/run_version.c src/driver/run_reload.c src/driver/run_pause.c \
             src/driver/run_report.c src/driver/images.c src/driver/shown.c src/driver/turn.c src/driver/watch.c
DRIVER_HEADERS = $(wildcard src/driver/*.h)

FRONTEND_HEADERS = $(wildcard src/frontend/include/*.h) src/frontend/session.h src/frontend/facades.h \
                   src/frontend/checker.h
HEADERS = $(FRONTEND_HEADERS) $(wildcard src/interp/include/*.h) src/interp/text.h src/interp/fault.h src/interp/voice.h src/interp/slice.h src/interp/camera.h src/interp/target.h src/interp/made_image.h src/interp/pixels.h src/interp/stack.h src/test.h src/test_program.h

LIB_SRC = $(FRONTEND_SRC) $(INTERP_SRC)

# The one file of platform/ that needs no SDL, so `make check` and `make asan` test it.
MIXER_SRC = src/platform/mixer.c

# Only machine code is reloaded, so `wasm-check` leaves this out: it needs more of POSIX.
RELOAD_TEST = $(BUILD)/test_reload
TESTS = $(BUILD)/test_frontend $(BUILD)/test_parser $(BUILD)/test_check $(BUILD)/test_interp $(BUILD)/test_mixer \
        $(BUILD)/test_turn $(BUILD)/test_compare $(BUILD)/test_compiled $(BUILD)/test_recordings \
        $(BUILD)/test_patterns \
        $(RELOAD_TEST)

# The lexer's committed token dump (#141). Committed rather than generated so a
# change to what the lexer reads is a diff someone reviews. After an edit to
# reference.ludo, `make tokens` regenerates it.
TOKEN_SRC = docs/spec/reference/reference.ludo
TOKEN_DUMP = src/frontend/tests/reference.tokens
AST_DUMP = src/frontend/tests/reference.ast
PARSER_INPUTS = $(wildcard src/frontend/tests/corpus/parser/*) $(FUZZ_INPUTS) \
                $(wildcard docs/spec/reference/libs/vec-utils/*.ludo)

# The fuzz target's committed corpus is the permanent regression suite (#131).
# The reference program's own files are replayed beside it, so they stay seeds
# without being copied in.
FUZZ_SRC = src/frontend/tests/fuzz_lexer.c
FUZZ_CORPUS = src/frontend/tests/corpus/lexer
FUZZ_INPUTS = $(wildcard $(FUZZ_CORPUS)/*) $(wildcard docs/spec/reference/*.ludo) \
              $(wildcard src/frontend/tests/reject/*.ludo) \
              $(wildcard src/frontend/tests/reject/*/*.ludo)

.PHONY: all test run-tests check wasm-check cross clean format format-check standard tokens tokens-check ast ast-check coverage error-table reject-corpus package-check fuzz fuzz-lexer fuzz-parser

all: $(BUILD)/ludo

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/ludo: $(DRIVER_SRC) $(HEADLESS_SRC) $(DRIVER_HEADERS) $(COMPILER_SRC) $(COMPILER_HEADERS) $(LIB_SRC) $(HEADERS) | $(BUILD)
	$(CC) $(ALL_CFLAGS) -o $@ $(DRIVER_SRC) $(HEADLESS_SRC) $(COMPILER_SRC) $(LIB_SRC) $(LDLIBS)

$(BUILD)/test_frontend: src/frontend/tests/test_frontend.c $(FRONTEND_SRC) $(FRONTEND_HEADERS) src/test.h src/test_program.h | $(BUILD)
	$(CC) $(ALL_CFLAGS) -o $@ src/frontend/tests/test_frontend.c $(FRONTEND_SRC) $(LDLIBS)

$(BUILD)/test_parser: src/frontend/tests/test_parser.c $(FRONTEND_SRC) $(FRONTEND_HEADERS) src/test.h src/test_program.h | $(BUILD)
	$(CC) $(ALL_CFLAGS) -o $@ src/frontend/tests/test_parser.c $(FRONTEND_SRC) $(LDLIBS)

$(BUILD)/test_check: src/frontend/tests/test_check.c $(FRONTEND_SRC) $(FRONTEND_HEADERS) src/test.h src/test_program.h | $(BUILD)
	$(CC) $(ALL_CFLAGS) -o $@ src/frontend/tests/test_check.c $(FRONTEND_SRC) $(LDLIBS)

$(BUILD)/test_interp: src/interp/tests/test_interp.c $(LIB_SRC) $(HEADERS) | $(BUILD)
	$(CC) $(ALL_CFLAGS) -o $@ src/interp/tests/test_interp.c $(INTERP_SRC) $(FRONTEND_SRC) $(LDLIBS)

$(BUILD)/test_mixer: src/platform/tests/test_mixer.c $(MIXER_SRC) src/platform/mixer.h src/frontend/arena.c $(HEADERS) | $(BUILD)
	$(CC) $(ALL_CFLAGS) -o $@ src/platform/tests/test_mixer.c $(MIXER_SRC) src/frontend/arena.c $(LDLIBS)

# The runner over a made-up host, so it needs platform/'s header and none of SDL's.
TURN_SRC = $(RUNNER_SRC) src/driver/bindings.c src/driver/engine.c src/driver/load.c src/driver/report.c \
           src/driver/tests/made_up_host.c
$(BUILD)/test_turn: src/driver/tests/test_turn.c $(TURN_SRC) src/driver/tests/made_up_host.h $(DRIVER_HEADERS) src/platform/include/ludo_platform.h $(COMPILER_SRC) $(COMPILER_HEADERS) $(LIB_SRC) $(HEADERS) | $(BUILD)
	$(CC) $(ALL_CFLAGS) -Isrc/platform/include -o $@ src/driver/tests/test_turn.c $(TURN_SRC) $(COMPILER_SRC) $(LIB_SRC) $(LDLIBS)

# The same runner with compiled code, whose files are saved while it plays (#243). It writes
# them in a folder beside the binary.
$(BUILD)/test_reload: src/driver/tests/test_reload.c $(TURN_SRC) src/driver/tests/made_up_host.h $(DRIVER_HEADERS) src/platform/include/ludo_platform.h $(COMPILER_SRC) $(COMPILER_HEADERS) $(LIB_SRC) $(HEADERS) | $(BUILD)
	$(CC) $(ALL_CFLAGS) -Isrc/platform/include -o $@ src/driver/tests/test_reload.c $(TURN_SRC) $(COMPILER_SRC) $(LIB_SRC) $(LDLIBS)

# Whole programs, played twice over the stub host and compared (#240).
COMPARE_SRC = src/driver/tests/compare.c src/driver/bindings.c src/driver/engine.c src/driver/load.c \
              src/driver/report.c src/driver/turn.c
$(BUILD)/test_compare: src/driver/tests/test_compare.c $(COMPARE_SRC) src/driver/tests/compare.h $(DRIVER_HEADERS) $(LIB_SRC) $(HEADERS) | $(BUILD)
	$(CC) $(ALL_CFLAGS) -o $@ src/driver/tests/test_compare.c $(COMPARE_SRC) $(LIB_SRC) $(LDLIBS)

# The same comparison, of the interpreter with compiled code (#241). A subject's programs are
# in a programs_*.c of its own (src/driver/tests/compiled.h).
COMPILED_PROGRAMS = $(wildcard src/driver/tests/programs_*.c)
$(BUILD)/test_compiled: src/driver/tests/test_compiled.c $(COMPILED_PROGRAMS) $(COMPARE_SRC) src/driver/tests/compare.h src/driver/tests/compiled.h $(DRIVER_HEADERS) $(COMPILER_SRC) $(COMPILER_HEADERS) $(LIB_SRC) $(HEADERS) | $(BUILD)
	$(CC) $(ALL_CFLAGS) -o $@ src/driver/tests/test_compiled.c $(COMPILED_PROGRAMS) $(COMPARE_SRC) $(COMPILER_SRC) $(LIB_SRC) $(LDLIBS)

# mypong's recorded Matches, played by its rules (#271). `$(BUILD)/test_recordings plain_returns`
# plays one alone. The program and the recordings are read when it runs.
$(BUILD)/test_recordings: src/driver/tests/test_recordings.c $(COMPARE_SRC) src/driver/tests/compare.h $(DRIVER_HEADERS) $(COMPILER_SRC) $(COMPILER_HEADERS) $(LIB_SRC) $(HEADERS) | $(BUILD)
	$(CC) $(ALL_CFLAGS) -o $@ src/driver/tests/test_recordings.c $(COMPARE_SRC) $(COMPILER_SRC) $(LIB_SRC) $(LDLIBS)

# The programs in the ludo skill's patterns.md, played from the page itself (#308), which is
# read when it runs.
$(BUILD)/test_patterns: src/driver/tests/test_patterns.c $(COMPARE_SRC) src/driver/tests/compare.h $(DRIVER_HEADERS) $(COMPILER_SRC) $(COMPILER_HEADERS) $(LIB_SRC) $(HEADERS) | $(BUILD)
	$(CC) $(ALL_CFLAGS) -o $@ src/driver/tests/test_patterns.c $(COMPARE_SRC) $(COMPILER_SRC) $(LIB_SRC) $(LDLIBS)

$(BUILD)/fuzz_replay: src/frontend/tests/fuzz_replay.c $(FUZZ_SRC) $(FRONTEND_SRC) $(FRONTEND_HEADERS) src/test.h src/test_program.h | $(BUILD)
	$(CC) $(ALL_CFLAGS) -o $@ src/frontend/tests/fuzz_replay.c $(FUZZ_SRC) $(FRONTEND_SRC) $(LDLIBS)

# One binary per library; the exit code is the verdict. The corpus replay and
# the token dump ride along, so `make check` runs both under the sanitizers.
test: run-tests $(BUILD)/fuzz_replay $(BUILD)/fuzz_parser_replay tokens-check ast-check error-table reject-corpus package-check
	@echo "run $(BUILD)/fuzz_replay"; $(BUILD)/fuzz_replay $(FUZZ_INPUTS)
	@echo "run $(BUILD)/fuzz_parser_replay"; $(BUILD)/fuzz_parser_replay $(PARSER_INPUTS)

# What a test binary is started with, if not by itself: `wasm-check` sets it to Node, and
# nightly.yml to Valgrind.
TEST_RUNNER =
run-tests: $(TESTS)
	@for t in $(TESTS); do echo "run $$t"; $(TEST_RUNNER) $$t || { echo "FAILED $$t" >&2; exit 1; }; done

ast: $(BUILD)/ludo
	$(BUILD)/ludo ast $(TOKEN_SRC) > $(AST_DUMP)

ast-check: $(BUILD)/ludo
	@echo "diff $(AST_DUMP)"
	@$(BUILD)/ludo ast $(TOKEN_SRC) > $(BUILD)/reference.ast && \
	  diff -u $(AST_DUMP) $(BUILD)/reference.ast \
	  || { echo "AST dump invalid or out of date: run make ast and review the diff"; exit 1; }

$(BUILD)/fuzz_parser_replay: src/frontend/tests/fuzz_replay.c src/frontend/tests/fuzz_parser.c $(FRONTEND_SRC) $(FRONTEND_HEADERS) | $(BUILD)
	$(CC) $(ALL_CFLAGS) -o $@ src/frontend/tests/fuzz_replay.c src/frontend/tests/fuzz_parser.c $(FRONTEND_SRC) $(LDLIBS)

# #49's hole-finder (#139): run the reference program headless against every
# stub table and print what never executed. A report, not a gate, so neither
# `test` nor CI runs it; src/interp/coverage.exempt says what it does not count.
COVERAGE_EXEMPT = src/interp/coverage.exempt
coverage: $(BUILD)/ludo
	$(BUILD)/ludo coverage $(TOKEN_SRC) $(COVERAGE_EXEMPT)

# The ludo skill's diagnostic table: every diagnostic has a row, every row a
# diagnostic, and every verified fix still checks clean (tools/check-error-table.py).
error-table: $(BUILD)/ludo
	@python3 tools/check-error-table.py $(BUILD)/ludo

# One ill-formed program per clause that rejects one (#149): the driver's own
# output against each file's header, and the index against the spec. How to add
# a case is at the top of src/frontend/tests/reject/INDEX.
reject-corpus: $(BUILD)/ludo
	@python3 tools/check-reject-corpus.py $(BUILD)/ludo

# What `make play-web` writes and refuses (#228), over a made-up web runner: the packaging is
# this CLI and Python, so it needs neither Emscripten nor a browser.
package-check: $(BUILD)/ludo
	@python3 tools/check-package.py $(BUILD)/ludo

tokens: $(BUILD)/ludo
	$(BUILD)/ludo tokens $(TOKEN_SRC) > $(TOKEN_DUMP)

tokens-check: $(BUILD)/ludo
	@echo "diff $(TOKEN_DUMP)"
	@$(BUILD)/ludo tokens $(TOKEN_SRC) | diff -u $(TOKEN_DUMP) - \
	  || { echo "token dump out of date: run make tokens and review the diff"; exit 1; }

# libFuzzer is clang's, not zig cc's, so the fuzz build names its own
# compiler. New inputs land in $(BUILD)/fuzz-corpus; a finding worth keeping is
# minimised and committed to $(FUZZ_CORPUS) by hand.
FUZZ_CC ?= clang
FUZZ_TIME ?= 60
$(BUILD)/fuzz_lexer: $(FUZZ_SRC) $(FRONTEND_SRC) $(FRONTEND_HEADERS) src/test.h src/test_program.h | $(BUILD)
	$(FUZZ_CC) $(STD) $(WARNINGS) -O1 -g $(INCLUDES) -fsanitize=fuzzer,address,undefined \
	  -fno-sanitize-recover=all -o $@ $(FUZZ_SRC) $(FRONTEND_SRC) $(LDLIBS)

fuzz: fuzz-lexer fuzz-parser

fuzz-lexer: $(BUILD)/fuzz_lexer
	mkdir -p $(BUILD)/fuzz-corpus
	$(BUILD)/fuzz_lexer -max_total_time=$(FUZZ_TIME) \
	  $(BUILD)/fuzz-corpus $(FUZZ_CORPUS) docs/spec/reference

$(BUILD)/fuzz_parser: src/frontend/tests/fuzz_parser.c $(FRONTEND_SRC) $(FRONTEND_HEADERS) | $(BUILD)
	$(FUZZ_CC) $(STD) $(WARNINGS) -O1 -g $(INCLUDES) -fsanitize=fuzzer,address,undefined \
	  -fno-sanitize-recover=all -o $@ src/frontend/tests/fuzz_parser.c $(FRONTEND_SRC) $(LDLIBS)

fuzz-parser: $(BUILD)/fuzz_parser
	mkdir -p $(BUILD)/fuzz-parser-corpus
	$(BUILD)/fuzz_parser -max_total_time=$(FUZZ_TIME) \
	  $(BUILD)/fuzz-parser-corpus src/frontend/tests/corpus/parser $(FUZZ_CORPUS) docs/spec/reference

# The everyday signal, identical on the macOS dev host and in Linux CI.
#
# It builds into its own directory. Sharing $(BUILD) with `test` would make the
# sanitized and unsanitized binaries the same targets: after a plain `make
# test` they are newer than their sources, make skips the rebuild, and `check`
# silently re-runs the unsanitized binaries and reports green.
#
# Under zig cc this is UBSan alone: zig drops `address` from SAN without a word.
# `make asan` is the run that has it.
check:
	$(MAKE) BUILD="$(BUILD)/san" EXTRA="$(SAN) $(EXTRA)" test

# The same suite under a compiler that has ASan, once tools/check-asan.sh has
# seen it catch a use after free. -w: warnings are the pinned zig cc's to give.
ASAN_CC ?= cc
.PHONY: asan
asan:
	tools/check-asan.sh $(ASAN_CC)
	$(MAKE) CC="$(ASAN_CC)" BUILD="$(BUILD)/asan" CFLAGS="$(CFLAGS) -w" check

# The same test binaries, from the same list, as 32-bit WebAssembly under Node
# (#225): the web build is this code. zig cc only, as `cross` is, for its WASI C
# library. The checker and the evaluator recurse, so the stack is set here, to the
# 8 MiB a Linux program gets, and not left to the linker.
WASM_STACK = 8388608
NODE ?= node
wasm-check:
	$(MAKE) CC="$(CC) --target=wasm32-wasi" BUILD="$(BUILD)/wasm" RELOAD_TEST= \
	  EXTRA="-Wl,-z,stack-size=$(WASM_STACK) $(EXTRA)" \
	  TEST_RUNNER="$(NODE) --no-warnings tools/run-wasm.mjs" run-tests

# The SDL3 host (#150), apart from everything above so that `make check` needs
# neither SDL3, cmake nor a network. tools/build-sdl3.sh is the pin; the first
# `make sdl3` downloads and builds it, and later ones do nothing. The prefix is
# outside $(BUILD) so that `make clean` does not cost an SDL build.
SDL3_PREFIX ?= .deps/sdl3
SDL3_STAMP = $(SDL3_PREFIX)/ludo-sdl3.stamp
HOST_SRC = src/platform/platform.c src/platform/draw.c src/platform/input.c \
           src/platform/storage.c src/platform/font.c src/platform/png.c src/platform/audio.c src/platform/window.c \
           src/platform/overlay.c src/platform/folder.c \
           $(MIXER_SRC)
# What differs between a desktop and a browser is a file for each, and not a conditional
# (ADR-0006 R3).
DESKTOP_SRC = $(HOST_SRC) src/platform/native.c
PLATFORM_SRC = $(DESKTOP_SRC) src/platform/folder_posix.c
WINDOWS_PLATFORM_SRC = $(DESKTOP_SRC) src/platform/folder_windows.c
WEB_PLATFORM_SRC = $(HOST_SRC) src/platform/web.c
PLATFORM_HEADERS = $(wildcard src/platform/include/*.h) src/platform/platform.h src/platform/mixer.h
# -isystem: our warning set is not SDL's. The libraries are what a static SDL
# itself needs; X11 and the audio servers are loaded at run time.
PLATFORM_CFLAGS = -Isrc/platform/include -isystem $(SDL3_PREFIX)/include
PLATFORM_LDLIBS = $(SDL3_PREFIX)/lib/libSDL3.a $(LDLIBS) -ldl -lpthread

.PHONY: sdl3 play platform-test platform-check
sdl3: $(SDL3_STAMP)

$(SDL3_STAMP): tools/build-sdl3.sh
	tools/build-sdl3.sh $(SDL3_PREFIX)

$(BUILD)/test_platform: src/platform/tests/test_platform.c $(PLATFORM_SRC) $(PLATFORM_HEADERS) $(LIB_SRC) $(HEADERS) $(SDL3_STAMP) | $(BUILD)
	$(CC) $(ALL_CFLAGS) $(PLATFORM_CFLAGS) -o $@ src/platform/tests/test_platform.c $(PLATFORM_SRC) $(LIB_SRC) $(PLATFORM_LDLIBS)

# The CLI that plays: build/play/ludo docs/spec/reference/reference.ludo
play: $(BUILD)/play/ludo

$(BUILD)/play/ludo: $(DRIVER_SRC) $(RUNNER_SRC) $(DRIVER_HEADERS) $(PLATFORM_SRC) $(PLATFORM_HEADERS) $(COMPILER_SRC) $(COMPILER_HEADERS) $(LIB_SRC) $(HEADERS) $(SDL3_STAMP) | $(BUILD)
	mkdir -p $(BUILD)/play
	$(CC) $(ALL_CFLAGS) $(PLATFORM_CFLAGS) -o $@ $(DRIVER_SRC) $(RUNNER_SRC) $(PLATFORM_SRC) $(COMPILER_SRC) $(LIB_SRC) $(PLATFORM_LDLIBS)

# The same CLI for x86-64 Windows, cross-compiled: one file, with SDL3 inside. zig cc
# only, as `cross` is. The manifest makes the C library's paths UTF-8, which SDL's are.
WINDOWS_SDL3_PREFIX ?= .deps/sdl3-windows
WINDOWS_SDL3_STAMP = $(WINDOWS_SDL3_PREFIX)/ludo-sdl3.stamp
WINDOWS_CC = $(CC) --target=x86_64-windows-gnu $(ALL_CFLAGS) -Isrc/platform/include -isystem $(WINDOWS_SDL3_PREFIX)/include
WINDOWS_LDLIBS = $(WINDOWS_SDL3_PREFIX)/lib/libSDL3.a -luser32 -lgdi32 -lwinmm -limm32 -lole32 \
                 -loleaut32 -lversion -luuid -ladvapi32 -lsetupapi -lshell32

.PHONY: play-windows
play-windows: $(BUILD)/windows/ludo.exe

$(WINDOWS_SDL3_STAMP): tools/build-sdl3.sh
	tools/build-sdl3.sh $(WINDOWS_SDL3_PREFIX) windows

$(BUILD)/windows/ludo.exe: $(DRIVER_SRC) $(RUNNER_SRC) $(DRIVER_HEADERS) $(WINDOWS_PLATFORM_SRC) $(PLATFORM_HEADERS) $(COMPILER_SRC) $(COMPILER_HEADERS) $(LIB_SRC) $(HEADERS) src/driver/ludo.rc src/driver/ludo.manifest $(WINDOWS_SDL3_STAMP) | $(BUILD)
	mkdir -p $(BUILD)/windows
	$(WINDOWS_CC) -o $@ $(DRIVER_SRC) $(RUNNER_SRC) $(WINDOWS_PLATFORM_SRC) $(COMPILER_SRC) $(LIB_SRC) src/driver/ludo.rc $(WINDOWS_LDLIBS)

# The web build (#227, ADR-0069): the same host and runner, compiled by Emscripten, which
# only these targets need. One web runner serves every game, and a game's folder is
# that, the page and the game's own files.
#
#   make play-web GAME=examples/invaders/invaders.ludo    writes build/web/invaders/
#   make play-web GAME=main.ludo WEB_OUT=site/mine        writes site/mine/
WEB_SDL3_PREFIX ?= .deps/sdl3-web
WEB_SDL3_STAMP = $(WEB_SDL3_PREFIX)/ludo-sdl3.stamp
WEB_OPT = -O2
WEB_SRC = src/driver/web.c src/driver/bindings.c src/driver/engine.c src/driver/load.c src/driver/report.c $(RUNNER_SRC)
WEB_CFLAGS = $(STD) $(WARNINGS) $(WEB_OPT) $(INCLUDES) -Isrc/platform/include -isystem $(WEB_SDL3_PREFIX)/include
# The stack is the 8 MiB of `wasm-check`, for the same reason.
WEB_LDFLAGS = -sENVIRONMENT=web -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=$(WASM_STACK) -lidbfs.js --pre-js src/web/files.js
# The page calls main, on the player's click, and reads the source that a fault is in.
WEB_LDFLAGS += -sINVOKE_RUN=0 -sEXPORTED_RUNTIME_METHODS=callMain,FS
WEB_RUNNER = $(BUILD)/web-runner

.PHONY: play-web web-check
$(WEB_SDL3_STAMP): tools/build-sdl3.sh tools/emscripten.sh
	tools/build-sdl3.sh $(WEB_SDL3_PREFIX) web

# ludo.wasm is written beside it.
$(WEB_RUNNER)/ludo.js: $(WEB_SRC) $(DRIVER_HEADERS) $(WEB_PLATFORM_SRC) $(PLATFORM_HEADERS) $(LIB_SRC) $(HEADERS) src/web/files.js $(WEB_SDL3_STAMP) | $(BUILD)
	tools/emscripten.sh check
	mkdir -p $(WEB_RUNNER)
	emcc $(WEB_CFLAGS) $(WEB_LDFLAGS) -o $@ $(WEB_SRC) $(WEB_PLATFORM_SRC) $(LIB_SRC) $(WEB_SDL3_PREFIX)/lib/libSDL3.a $(LDLIBS)

# The CLI chooses the files, and refuses a program that would not play. WEB_OUT is the
# folder to write, for a second game whose entry file has the same name. The two are read
# from the environment, because a path may hold what a shell or make would act on.
WEB_OUT ?=
play-web: export LUDO_GAME = $(value GAME)
play-web: export LUDO_WEB_OUT = $(value WEB_OUT)
play-web: $(WEB_RUNNER)/ludo.js $(BUILD)/ludo
	@test -f "$$LUDO_GAME" || { echo "usage: make play-web GAME=path/to/game.ludo [WEB_OUT=folder]" >&2; exit 2; }
	@python3 tools/package-web.py $(BUILD)/ludo $(WEB_RUNNER) "$$LUDO_GAME" \
	  "$${LUDO_WEB_OUT:-$(BUILD)/web/$$(basename -- "$$LUDO_GAME" .ludo)}"

# What pages.yml publishes at https://ludo-lang.github.io/ludo/ (#231, #287, #323): the folder
# play-web writes for each game, and a root page that links to them.
.PHONY: site
site:
	$(MAKE) play-web GAME=examples/invaders/invaders.ludo WEB_OUT=$(BUILD)/site/invaders
	$(MAKE) play-web GAME=examples/mypong/mypong.ludo WEB_OUT=$(BUILD)/site/mypong
	$(MAKE) play-web GAME=examples/rooftops/rooftops.ludo WEB_OUT=$(BUILD)/site/rooftops
	cp src/web/site.html $(BUILD)/site/index.html

# Builds the games it plays with play-web, so $(MAKE) and its variables go along.
web-check: $(WEB_RUNNER)/ludo.js $(BUILD)/ludo
	MAKE='$(MAKE)' $(NODE) tools/check-web.mjs $(BUILD)/web

# The host by itself, and then the CLI over it, as a player would start it.
platform-test: $(BUILD)/test_platform $(BUILD)/play/ludo
	$(BUILD)/test_platform $(BUILD)/test_platform.files
	python3 tools/check-play.py $(BUILD)/play/ludo

# Opens a window on the gpu renderer, so it needs an X server and a Vulkan driver.
# On a host without a display, `xvfb-run -a make platform-check`, which is what CI
# runs; without a GPU, Mesa's lavapipe is the driver (src/README.md).
platform-check:
	$(MAKE) BUILD="$(BUILD)/san" EXTRA="$(SAN) $(EXTRA)" platform-test

# How long a save takes to reach the screen, a cold start and a check, at the three sizes
# of ch8 6 (#254) and for mypong (#287). `measure` prints the numbers, and `measure-page`
# writes them to the page as well. A slow number fails neither. Without a display:
# `xvfb-run -a make measure`.
MEASURED = docs/save-to-screen.md
.PHONY: measure measure-page
measure: $(BUILD)/play/ludo
	python3 tools/measure_times.py $(BUILD)/play/ludo

measure-page: $(BUILD)/play/ludo
	python3 tools/measure_times.py $(BUILD)/play/ludo --write $(MEASURED)

# Compile-only cross checks, of everything but platform/. ADR-0020's single-binary cross-compilation claim
# is untested without them. zig cc only; a swapped CC will not have --target.
cross:
	$(MAKE) cross-each TARGET=aarch64-macos
	$(MAKE) cross-each TARGET=x86_64-windows-gnu

.PHONY: cross-each
cross-each:
	@echo "cross $(TARGET)"
	@for f in $(DRIVER_SRC) $(HEADLESS_SRC) $(RUNNER_SRC) $(COMPILER_SRC) $(LIB_SRC); do \
	  $(CC) $(STD) $(WARNINGS) $(INCLUDES) -Isrc/platform/include --target=$(TARGET) -c $$f -o /dev/null || exit 1; \
	done

# clang-format is not shipped by zig, and its output drifts between releases, so
# the pin lives here and uvx fetches it: CI and every host format alike (see
# docs/agents/c-standard.md).
CLANG_FORMAT_VERSION := 18.1.8
CLANG_FORMAT ?= uvx --from clang-format==$(CLANG_FORMAT_VERSION) clang-format

format:
	$(CLANG_FORMAT) -i `git ls-files '*.c' '*.h'`

format-check:
	$(CLANG_FORMAT) --dry-run -Werror `git ls-files '*.c' '*.h'`

standard:
	python3 tools/check-c-standard.py

clean:
	rm -rf $(BUILD)
