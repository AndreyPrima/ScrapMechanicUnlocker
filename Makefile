CC        = gcc
WINCC     = x86_64-w64-mingw32-gcc
WINDRES   = x86_64-w64-mingw32-windres

CORE_SRC  := src/smerr.c src/fs_util.c src/outfits.c src/outfits_parse.c             src/catalog.c src/unlock.c src/steam.c src/service.c src/prefs.c
TEST_SRC  := tests/test_main.c
HDRS      := $(wildcard src/*.h)
INCS      := $(wildcard src/*.inc)
DEPS      := $(HDRS) $(INCS)

CC_STD    = $(if $(shell $(CC) -std=c23 -x c -E - </dev/null >/dev/null 2>&1 && echo 1),-std=c23,-std=c2x)
WINCC_STD = $(if $(shell $(WINCC) -std=c23 -x c -E - </dev/null >/dev/null 2>&1 && echo 1),-std=c23,-std=c2x)

CFLAGS_COMMON := -O2 -Wall -Wextra -Wpedantic
CFLAGS_POSIX  = $(CC_STD) $(CFLAGS_COMMON) -D_XOPEN_SOURCE=700
CFLAGS_ASAN   := -std=c23 -O1 -g -Wall -Wextra -Wpedantic -D_XOPEN_SOURCE=700                 -fsanitize=address,undefined
CFLAGS_WIN    = $(WINCC_STD) $(CFLAGS_COMMON) -D_WIN32_WINNT=0x0601 -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN

GTK_CFLAGS := $(shell pkg-config --cflags gtk+-3.0 2>/dev/null)
GTK_LIBS   := $(shell pkg-config --libs gtk+-3.0 2>/dev/null)

.PHONY: all linux windows test asan clean

all: linux

linux: sm-unlocker-linux

sm-unlocker-linux: $(CORE_SRC) src/ui_gtk.c src/view_gtk.c $(DEPS)
	$(CC) $(CFLAGS_POSIX) $(GTK_CFLAGS) -o $@ $(CORE_SRC) src/ui_gtk.c src/view_gtk.c $(GTK_LIBS) -s

app_res.o: src/app.rc src/app.manifest
	$(WINDRES) -Isrc src/app.rc -O coff -o $@

windows: sm-unlocker-windows.exe

sm-unlocker-windows.exe: $(CORE_SRC) src/ui_win32.c src/view_win32.c app_res.o $(DEPS)
	$(WINCC) $(CFLAGS_WIN) -mwindows -municode -o $@ $(CORE_SRC) src/ui_win32.c src/view_win32.c app_res.o      -lcomdlg32 -luser32 -lgdi32 -ldwmapi -ladvapi32 -lshell32 -lole32 -lcomctl32 -s

test: build_test
	./build_test

build_test: $(CORE_SRC) $(TEST_SRC) $(DEPS)
	$(CC) $(CFLAGS_POSIX) -Isrc -o $@ $(CORE_SRC) $(TEST_SRC)

asan: build_test_asan
	./build_test_asan

build_test_asan: $(CORE_SRC) $(TEST_SRC) $(DEPS)
	$(CC) $(CFLAGS_ASAN) -Isrc -o $@ $(CORE_SRC) $(TEST_SRC)

clean:
	rm -f sm-unlocker-linux sm-unlocker-windows.exe app_res.o build_test build_test_asan
