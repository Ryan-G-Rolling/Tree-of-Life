#ifndef STAGE1_UI_INTERNAL_H
#define STAGE1_UI_INTERNAL_H
#include "raylib.h"
#include "ui.h"
#define UI_W 1280
#define UI_H 720
enum { PAGE_MAIN, PAGE_MUTATION, PAGE_SPECIATION, PAGE_NEW_GAME, PAGE_EXIT };
enum { BTN_COLLECT=1, BTN_UPGRADE, BTN_MUTATION, BTN_SPECIATION,
       BTN_SAVE, BTN_LOAD, BTN_NEW, BTN_PAUSE, BTN_BACK,
       BTN_CHOOSE, BTN_EVOLVE, BTN_CONFIRM_NEW, BTN_CANCEL_EXIT, BTN_CONFIRM_EXIT };
typedef struct {
    Rectangle rect;
    int kind, id;
    bool enabled;
    const char *label;
} UiButton;
typedef struct {
    Font font;
    RenderTexture2D canvas;
    Texture2D organisms[3];
    UiButton buttons[24];
    int count, page, file_command;
    bool paused, quit;
    char message[256];
    bool error;
    float message_left, pulse;
} UiState;
extern UiState g_ui;
extern const Color COL_BG, COL_PANEL, COL_LINE, COL_TEXT, COL_DIM;
extern const Color COL_ACCENT, COL_ATP, COL_BIOMASS, COL_DNA, COL_TEAL, COL_BAD;
void ui_text(const char *text, float x, float y, float size, Color color);
void ui_wrap(const char *text, float x, float y, float width, float size, Color color);
void ui_panel(Rectangle r);
void ui_button(Rectangle r, int kind, int id, bool enabled, const char *label);
void screens_build(const GameState *game);
Vector2 input_mouse(void);
int input_clicked(void);
bool ui_quit_requested(void);
void ui_request_exit(void);
#endif
