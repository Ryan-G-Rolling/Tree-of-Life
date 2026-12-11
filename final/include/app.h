#ifndef APP_H
#define APP_H
#include "profile.h"
typedef enum { APP_HOME, APP_GAME, APP_PAUSE, APP_SLOTS, APP_NAME, APP_SETTINGS, APP_HELP, APP_CREDITS, APP_LIBRARY, APP_CONFIRM, APP_SAVE_ERROR } AppPage;
typedef struct {
    UserProfile *profile; AppPage page, return_page, settings_parent, confirm_parent;
    int active, selected, focus, pending, settings_tab, quality_override;
    double accumulator, autosave;
    bool save_failed;
    bool loaded, quit, new_mode, rename, cli_size;
    char name[97], message[256];
} App;
enum { B_CONTINUE=1,B_NEW,B_SLOTS,B_LIBRARY,B_SETTINGS,B_HELP,B_CREDITS,B_EXIT,B_BACK,
       B_RESUME,B_SAVE,B_HOME,B_LOAD,B_RENAME,B_DELETE,B_RESTORE,B_NAME_OK,B_YES,B_NO,
       B_SPECIES,B_ACHIEVEMENTS,B_DEFAULTS,B_MUTE,B_FULLSCREEN,B_QUALITY,
       B_MASTER_MINUS,B_MASTER_PLUS,B_MUSIC_MINUS,B_MUSIC_PLUS,B_SFX_MINUS,B_SFX_PLUS,
       B_SOUND_TAB,B_DISPLAY_TAB,B_SLOT1=40,B_SLOT2,B_SLOT3 };
extern App g_app;
void app_command(GameState *game,int command);
void app_advance(GameState *game,double seconds);
void app_init(UserProfile *p,int ss_override,bool cli_size);
void app_tick(GameState *game);
bool app_playing(void);
bool app_shell(void);
bool app_save(GameState *game);
void app_observe(const GameState *game);
void app_draw(void);
void app_draw_hud(void);
void app_request_close(GameState *game);
void app_apply_settings(void);
void app_capture_pages(const GameState *game);
#endif
