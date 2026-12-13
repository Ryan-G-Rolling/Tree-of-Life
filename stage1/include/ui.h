#ifndef STAGE1_UI_H
#define STAGE1_UI_H
#include "game_types.h"
void ui_init(void);
bool ui_update(const GameState *game, GameAction *pending_action);
void ui_render(const GameState *game, const ActionResult *last_result);
void ui_shutdown(void);
void ui_notify_result(const GameState *game, GameAction action, ActionResult result);
/* File IO remains in main; the view only requests it. */
int ui_file_command(void); /* 1 save, 2 load, 3 confirmed new game */
bool ui_paused(void);
void ui_message(const char *text, bool error);
void ui_set_page(int page); /* screenshot QA, same page renderer */
void ui_capture(const GameState *game, const char *path);
#endif
