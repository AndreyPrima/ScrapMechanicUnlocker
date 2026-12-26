CC        ?= gcc
WINCC     ?= x86_64-w64-mingw32-gcc

CORE_SRC  := src/outfits.c src/unlock.c src/steam.c src/service.c src/prefs.c
TEST_SRC  := tests/test_main.c

CFLAGS_COMMON := -std=c11 -O2 -Wall -Wextra -Wpedantic
CFLAGS_POSIX  := $(CFLAGS_COMMON) -D_XOPEN_SOURCE=700
CFLAGS_WIN    := $(CFLAGS_COMMON) -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN

GTK_CFLAGS := $(shell pkg-config --cflags gtk+-3.0 2>/dev/null)
GTK_LIBS   := $(shell pkg-config --libs gtk+-3.0 2>/dev/null)

.PHONY: all linux windows test asan clean

all: linux

linux: sm-unlocker-linux

sm-unlocker-linux: $(CORE_SRC) src/ui_gtk.c
	$(CC) $(CFLAGS_POSIX) $(GTK_CFLAGS) -o $@ $(CORE_SRC) src/ui_gtk.c $(GTK_LIBS) -s

windows: sm-unlocker-windows.exe

sm-unlocker-windows.exe: $(CORE_SRC) src/ui_win32.c
	$(WINCC) $(CFLAGS_WIN) -mwindows -municode -o $@ $(CORE_SRC) src/ui_win32.c \
		-lcomdlg32 -luser32 -lgdi32 -ldwmapi -ladvapi32 -s

test: build_test
	./build_test

build_test: $(filter-out src/prefs.c,$(CORE_SRC)) $(TEST_SRC)
	$(CC) $(CFLAGS_POSIX) -Isrc -o $@ $(filter-out src/prefs.c,$(CORE_SRC)) $(TEST_SRC)

asan: $(filter-out src/prefs.c,$(CORE_SRC)) $(TEST_SRC)
	$(CC) -std=c11 -O1 -g -Wall -Wextra -Wpedantic -D_XOPEN_SOURCE=700 \
		-fsanitize=address,undefined -Isrc -o build_test_asan \
		$(filter-out src/prefs.c,$(CORE_SRC)) $(TEST_SRC)
	./build_test_asan

clean:
	rm -f sm-unlocker-linux sm-unlocker-windows.exe build_test build_test_asan
