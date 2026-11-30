# Tree of Life · 最终集成版构建
#
# 三方合一：
#   A 控制层      src/game.c economy.c save.c
#   B 规则层      src/evolution.c species.c environment.c prestige.c legacy.c
#   C 界面层      src/main.c ui.c render.c screens.c input.c atmosphere.c ui_adapter.c
#
# 与单独开发版的差别：不再有 tests/mock 或 rules_stub，UI 直接查询真实 A/B。
#
#     mingw32-make            # 构建 treeoflife.exe
#     ./treeoflife.exe        # 必须在工程根目录运行（assets/ 是相对路径）
#     ./treeoflife.exe --shot --ss 3   # 4K 截图
#
CC      = gcc
STD     ?= -std=c11
WARN    ?= -Wall -Wextra -Wno-unused-parameter
OPT     ?= -O2
RAYLIB_DIR ?= .local/deps/raylib-5.5_win64_mingw-w64
INC     ?= -Iinclude -Idata
ifneq ($(wildcard $(RAYLIB_DIR)/include/raylib.h),)
INC += -I$(RAYLIB_DIR)/include
LIBS = $(RAYLIB_DIR)/lib/libraylib.a -lopengl32 -lgdi32 -lwinmm -lole32 -lshell32 -lm
endif
LIBS    ?= -lraylib -lopengl32 -lgdi32 -lwinmm -lole32 -lshell32 -lm

TARGET  := treeoflife.exe
TARGET_TRIPLE := $(shell $(CC) -dumpmachine)
ifneq (,$(findstring mingw,$(TARGET_TRIPLE)))
APP_LDFLAGS := -mwindows
APP_RESOURCE := build/app_resource.o
LAUNCHER := PlayTreeOfLife.exe
endif
WINDRES ?= windres

# ---- 单文件发布（make dist）--------------------------------------------------
# 把 assets/ 里的字体、两张纹理、三个音效用 objcopy 编成 .o 链进 exe，
# 运行时从内存解码，不需要旁边的 assets/ 目录；再 -static 把 libgcc 也并进去，
# 结果只有一个依赖系统 DLL（user32/gdi32/opengl32 等）的 TreeOfLife.exe。
DIST_DIR   := deliverables
DIST_EXE   := $(DIST_DIR)/TreeOfLife.exe
EMB_DIR    := build/emb
# 19 张形态族插画（第 18 版标本摄影风）也要进单文件 exe，
# 否则脱离 assets/tex/morph/ 后生物会整片消失。
MORPH_EMB_NAMES := coccus rod eukaryote colony tissue symbio neural techno \
                   diatom ciliate amoeba filament spiral fish jelly fern fungus coral hive
MORPH_EMB_OBJS  := $(addprefix $(EMB_DIR)/morph_,$(addsuffix .o,$(MORPH_EMB_NAMES)))
# 音效清单：objcopy 符号名由短文件名生成（hover.wav → _binary_hover_wav_start），
# 顺序必须与 include/embedded.h 的 EmbId 及 src/embedded.c 的两个数组一致。
SFX_NAMES   := click buy evolve hover tab open close deny achieve crisis era reward speciate mutate
SFX_EMB_OBJS := $(addprefix $(EMB_DIR)/,$(addsuffix .o,$(SFX_NAMES)))
BGM_EMB_OBJS := $(EMB_DIR)/bgm_main.o
EMB_OBJS   := $(EMB_DIR)/font.o $(EMB_DIR)/nebula.o $(EMB_DIR)/specimen.o \
              $(SFX_EMB_OBJS) $(BGM_EMB_OBJS) \
              $(MORPH_EMB_OBJS)
EMB_OBJCOPY = objcopy -I binary -O pe-x86-64 -B i386:x86-64
DIST_LDFLAGS = -static -static-libgcc

CORE_SRC := src/game.c src/economy.c src/save.c \
            src/evolution.c src/species.c src/environment.c src/prestige.c src/legacy.c src/buffs.c
UI_SRC   := src/main.c src/ui.c src/render.c src/screens.c src/input.c src/atmosphere.c src/tex.c \
            src/profile.c src/app.c src/ui_adapter.c src/embedded.c src/codex.c src/habitat.c

RULES_SRC   := src/evolution.c src/species.c src/environment.c src/prestige.c src/legacy.c src/buffs.c
CONTROL_SRC := src/game.c src/economy.c src/save.c
B_OBJ       := $(RULES_SRC:%.c=build/%.o)
A_OBJ       := $(CONTROL_SRC:%.c=build/%.o)

SRC     := $(UI_SRC) $(CORE_SRC)
OBJ     := $(SRC:%.c=build/%.o)

CFLAGS      := $(STD) $(WARN) $(OPT) $(INC)
# 测试用最严的告警级别（与 B 的原始验收标准一致）
TEST_FLAGS  := -std=c11 -Wall -Wextra -Wpedantic -Werror -O2 $(INC)

# Windows 下没有 sh.exe，`mkdir -p` / `rm -rf` 会直接失败；按平台切换命令
ifeq ($(OS),Windows_NT)
# MinGW make can discover MSYS sh.exe; the recipes below use cmd syntax.
SHELL := cmd.exe
.SHELLFLAGS := /c
RUN_EXE = $(subst /,\,$(1))
MKDIR_P  = if not exist "$(subst /,\,$(1))" mkdir "$(subst /,\,$(1))"
CLEAN_CMD = if exist build rmdir /s /q build & if exist $(TARGET) del /q $(TARGET) & if exist PlayTreeOfLife.exe del /q PlayTreeOfLife.exe & del /q shot_*.png 2>nul & exit /b 0
EMB_COPY = copy /y "$(subst /,\,$(1))" "$(subst /,\,$(2))"
CDDIR    = cd /d $(subst /,\,$(1))
else
RUN_EXE = $(1)
MKDIR_P  = mkdir -p $(1)
CLEAN_CMD = rm -rf build $(TARGET) PlayTreeOfLife.exe shot_*.png
EMB_COPY = cp -f "$(1)" "$(2)"
CDDIR    = cd $(1)
endif

.PHONY: all clean glyphs run shot test dist report test-sfx test-layout

PYTHON ?= python

all: $(TARGET) $(LAUNCHER)

$(TARGET): $(OBJ) $(APP_RESOURCE)
	$(CC) $(OBJ) $(APP_RESOURCE) -o $@ $(LIBS) $(APP_LDFLAGS)

build/app_resource.o: assets/windows/app.rc assets/windows/treeoflife.ico include/release.h
	@$(call MKDIR_P,build)
	$(WINDRES) -Iinclude $< -O coff -o $@

build/launcher_resource.o: assets/windows/app.rc assets/windows/treeoflife.ico include/release.h
	@$(call MKDIR_P,build)
	$(WINDRES) -Iinclude -DTOL_LAUNCHER $< -O coff -o $@

PlayTreeOfLife.exe: src/launcher_win.c build/launcher_resource.o
	$(CC) $(STD) -Wall -Wextra -Wpedantic -Werror -O2 -municode -mwindows $^ -o $@ -lshell32 -static -static-libgcc

HEADERS := $(wildcard include/*.h data/*.h) src/game_internal.h

build/%.o: %.c $(HEADERS)
	@$(call MKDIR_P,$(dir $@))
	$(CC) $(CFLAGS) -c $< -o $@

# B 的规则层自测：29 组 / 130,943 项断言，只链接规则模块，不含 raylib
build/test_b.exe: tests/test_b.c $(B_OBJ)
	$(CC) $(TEST_FLAGS) $^ -lm -o $@

# 三方接线冒烟：A 的动作入口是否真的驱动了 B 的规则与存档
build/test_integration.exe: tests/test_integration.c $(A_OBJ) $(B_OBJ)
	$(CC) $(TEST_FLAGS) $^ -lm -o $@

build/test_regression.exe: tests/test_regression.c $(A_OBJ) $(B_OBJ)
	$(CC) $(TEST_FLAGS) $^ -lm -o $@

build/test_gameplay.exe: tests/test_gameplay.c $(A_OBJ) $(B_OBJ)
	$(CC) $(TEST_FLAGS) $^ -lm -o $@

build/test_codex.exe: tests/test_codex.c src/codex.c $(HEADERS)
	@$(call MKDIR_P,build)
	$(CC) $(TEST_FLAGS) $(filter %.c,$^) -o $@

test: build/test_b.exe build/test_integration.exe build/test_regression.exe build/test_gameplay.exe build/test_codex.exe
	@echo "=== rules layer (member B) ==="
	@$(call RUN_EXE,build/test_b.exe)
	@echo "=== integration wiring (A + B) ==="
	@$(call RUN_EXE,build/test_integration.exe)
	@$(call RUN_EXE,build/test_regression.exe)
	@$(call RUN_EXE,build/test_gameplay.exe)
	@$(call RUN_EXE,build/test_codex.exe)

# Separate binaries keep instrumented objects out of the release build.
SAN_FLAGS := -std=c11 -Wall -Wextra -Wpedantic -Werror -O1 -g $(INC) \
             -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer
SAN_TESTS := test_b test_integration test_regression test_gameplay test_codex
build/sanitize/test_codex.exe: tests/test_codex.c src/codex.c $(HEADERS)
	@$(call MKDIR_P,build/sanitize)
	$(CC) $(SAN_FLAGS) $(filter %.c,$^) -o $@
build/sanitize/%.exe: tests/%.c $(CONTROL_SRC) $(RULES_SRC) $(HEADERS)
	@$(call MKDIR_P,build/sanitize)
	$(CC) $(SAN_FLAGS) $< $(CONTROL_SRC) $(RULES_SRC) -lm -o $@

.PHONY: test-sanitize
test-sanitize: $(SAN_TESTS:%=build/sanitize/%.exe)
	$(call RUN_EXE,build/sanitize/test_b.exe)
	$(call RUN_EXE,build/sanitize/test_integration.exe)
	$(call RUN_EXE,build/sanitize/test_regression.exe)
	$(call RUN_EXE,build/sanitize/test_gameplay.exe)
	$(call RUN_EXE,build/sanitize/test_codex.exe)

build/demo_b.exe: tools/balance_sim.c $(B_OBJ)
	$(CC) $(TEST_FLAGS) $^ -lm -o $@

demo: build/demo_b.exe

# 1000 种子回归，原始批次与 JSON 写入 build/reports，验收摘要更新 observed.csv
report: build/demo_b.exe build/test_b.exe
	$(PYTHON) tools/reports/run_report.py

glyphs:
	python tools/gen_glyphs.py

run: $(TARGET)
	./$(TARGET)

shot: $(TARGET)
	./$(TARGET) --shot --ss 3

# ---- 单文件发布 --------------------------------------------------------------
# objcopy 的符号名取自**输入文件名**（带路径时斜杠也会变下划线），所以先把资源
# 拷成 build/emb/ 下的短名再转，符号才稳定是 _binary_font_ttf_start / _end。
$(EMB_DIR)/font.o: assets/fonts/ui_zh.ttf
	@$(call MKDIR_P,$(EMB_DIR))
	$(call EMB_COPY,$<,$(EMB_DIR)/font.ttf)
	$(call CDDIR,$(EMB_DIR)) && $(EMB_OBJCOPY) font.ttf font.o

$(EMB_DIR)/nebula.o: assets/tex/nebula.png
	@$(call MKDIR_P,$(EMB_DIR))
	$(call EMB_COPY,$<,$(EMB_DIR)/nebula.png)
	$(call CDDIR,$(EMB_DIR)) && $(EMB_OBJCOPY) nebula.png nebula.o

$(EMB_DIR)/specimen.o: assets/tex/specimen.png
	@$(call MKDIR_P,$(EMB_DIR))
	$(call EMB_COPY,$<,$(EMB_DIR)/specimen.png)
	$(call CDDIR,$(EMB_DIR)) && $(EMB_OBJCOPY) specimen.png specimen.o

# 音效：一张清单驱动 14 条规则（以前 click/buy/evolve 三段是手抄的，
# 加到第 4 个开始就是纯复制粘贴 —— 漏一段的表现是链接期找不到 _binary_*_wav_start）
define SFX_EMB_RULE
$(EMB_DIR)/$(1).o: assets/sfx/$(1).wav
	@$$(call MKDIR_P,$$(EMB_DIR))
	$$(call EMB_COPY,$$<,$$(EMB_DIR)/$(1).wav)
	$$(call CDDIR,$$(EMB_DIR)) && $$(EMB_OBJCOPY) $(1).wav $(1).o
endef
$(foreach s,$(SFX_NAMES),$(eval $(call SFX_EMB_RULE,$(s))))

# BGM 来自 assets/bgm/，但符号名必须稳定成 _binary_bgm_main_wav_start，
# 所以拷进 build/emb/ 时加一个 bgm_ 前缀（否则直接是 _binary_main_wav_start，
# 和将来可能出现的 assets/sfx/main.wav 撞名）。
$(EMB_DIR)/bgm_main.o: assets/bgm/main.wav
	@$(call MKDIR_P,$(EMB_DIR))
	$(call EMB_COPY,$<,$(EMB_DIR)/bgm_main.wav)
	$(call CDDIR,$(EMB_DIR)) && $(EMB_OBJCOPY) bgm_main.wav bgm_main.o

# 形态族插画：objcopy 的符号从短文件名生成（morph_coccus.png →
# _binary_morph_coccus_png_start），与 embedded.c 的声明一一对应。
define MORPH_EMB_RULE
$(EMB_DIR)/morph_$(1).o: assets/tex/morph/$(1).png
	@$$(call MKDIR_P,$$(EMB_DIR))
	$$(call EMB_COPY,$$<,$$(EMB_DIR)/morph_$(1).png)
	$$(call CDDIR,$$(EMB_DIR)) && $$(EMB_OBJCOPY) morph_$(1).png morph_$(1).o
endef
$(foreach m,$(MORPH_EMB_NAMES),$(eval $(call MORPH_EMB_RULE,$(m))))

# embedded.c 编两份：普通版（无宏，全部退回文件路径）与内嵌版（-DEMBED_ASSETS）。
build/emb_obj/embedded.o: src/embedded.c include/embedded.h
	@$(call MKDIR_P,build/emb_obj)
	$(CC) $(CFLAGS) -DEMBED_ASSETS -c $< -o $@

# 单文件 exe：复用普通构建的 .o，只把 embedded.o 换成内嵌版并追加资源 .o。
dist: $(OBJ) build/emb_obj/embedded.o $(EMB_OBJS) $(APP_RESOURCE)
	@$(call MKDIR_P,$(DIST_DIR))
	$(CC) $(filter-out build/src/embedded.o,$(OBJ)) build/emb_obj/embedded.o $(EMB_OBJS) $(APP_RESOURCE) \
	      -o $(DIST_EXE) $(LIBS) $(DIST_LDFLAGS) $(APP_LDFLAGS)
	@echo "dist: $(DIST_EXE)"

clean:
	@$(CLEAN_CMD)

# Exercise the real action-to-UI feedback path without opening a window.
build/test_click_feedback.exe: tests/test_click_feedback.c $(filter-out build/src/main.o,$(OBJ))
	$(CC) $(TEST_FLAGS) $^ -o $@ $(LIBS)

.PHONY: test-ui
test-ui: build/test_click_feedback.exe
	$(call RUN_EXE,build/test_click_feedback.exe)

# 音效体检：格式 / 时长 / 静音 / 削波 / 首尾淡入。不需要音频设备，
# 但要走 raylib 的 LoadWave，所以和 test-ui 一样链 $(LIBS)。
build/test_sfx.exe: tests/test_sfx.c
	$(CC) $(TEST_FLAGS) $< -o $@ $(LIBS)

test-sfx: build/test_sfx.exe
	$(call RUN_EXE,build/test_sfx.exe)

# Only reachable production layout sections are linked.
# PE/MinGW retains drawing references that ELF --gc-sections can discard.
LAYOUT_SRC := tests/test_ui_layout.c $(CORE_SRC) $(filter-out src/main.c,$(UI_SRC))
# 按「目标三元组」判断要不要链 raylib，而不是按 $(OS)：
# Git Bash 里必须 `OS=Unix mingw32-make`（让 mkdir/rm 走 POSIX 语法），
# 那时 $(OS) 是 Unix，但产物仍是 PE，只给 -lm 会缺 TextFormat/DrawTexturePro 等符号。
TRIPLE := $(shell $(CC) -dumpmachine)
ifneq (,$(findstring mingw,$(TRIPLE)))
LAYOUT_LIBS = $(LIBS)
else
LAYOUT_LIBS = -lm
endif
.PHONY: test-layout
build/test_ui_layout.exe: $(LAYOUT_SRC) $(HEADERS)
	@$(call MKDIR_P,build)
	$(CC) $(CFLAGS) -ffunction-sections -fdata-sections $(filter %.c,$^) \
	      -Wl,--gc-sections -o $@ $(LAYOUT_LIBS)
test-layout: build/test_ui_layout.exe
	$(call RUN_EXE,build/test_ui_layout.exe)

build/sanitize/test_ui_layout.exe: $(LAYOUT_SRC) $(HEADERS)
	@$(call MKDIR_P,build/sanitize)
	$(CC) $(SAN_FLAGS) -Wno-unused-parameter -ffunction-sections -fdata-sections \
	      $(filter %.c,$^) -Wl,--gc-sections $(LAYOUT_LIBS) -o $@


build/test_app.exe: tests/test_app.c $(filter-out build/src/main.o,$(OBJ))
	$(CC) $(TEST_FLAGS) $^ -o $@ $(LIBS)

.PHONY: test-app
test-app: build/test_app.exe
	$(call RUN_EXE,build/test_app.exe)
