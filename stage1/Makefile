# Standalone first-stage build. Core filenames and interfaces match the full version.
CC = gcc
RAYLIB_DIR ?= .local/deps/raylib-5.5_win64_mingw-w64
ifneq ($(wildcard ../final/.local/deps/raylib-5.5_win64_mingw-w64/include/raylib.h),)
RAYLIB_DIR = ../final/.local/deps/raylib-5.5_win64_mingw-w64
endif
INC = -Iinclude -Idata -I$(RAYLIB_DIR)/include
CFLAGS = -std=c11 -Wall -Wextra -Wpedantic -Werror -O2 $(INC)
CORE = src/game.c src/economy.c src/save.c src/species.c src/evolution.c src/environment.c src/legacy.c src/prestige.c src/buffs.c
UI = src/main.c src/ui.c src/render.c src/screens.c src/input.c
LIBS = $(RAYLIB_DIR)/lib/libraylib.a -lopengl32 -lgdi32 -lwinmm -lole32 -lshell32 -lm
ifeq ($(OS),Windows_NT)
SHELL = cmd.exe
.SHELLFLAGS = /c
MKDIR = if not exist build mkdir build
RUN_TEST = build\test_stage1.exe
else
MKDIR = mkdir -p build
RUN_TEST = build/test_stage1.exe
endif
.PHONY: all test
all: TreeOfLife-Stage1.exe
TreeOfLife-Stage1.exe: $(CORE) $(UI) $(wildcard include/*.h data/*.h) src/game_internal.h
	$(CC) $(CFLAGS) $(CORE) $(UI) -o $@ $(LIBS) -mwindows -static -static-libgcc
build/test_stage1.exe: tests/test_stage1.c $(CORE) $(wildcard include/*.h data/*.h) src/game_internal.h
	@$(MKDIR)
	$(CC) $(CFLAGS) tests/test_stage1.c $(CORE) -o $@ -lm
test: build/test_stage1.exe
	$(RUN_TEST)
