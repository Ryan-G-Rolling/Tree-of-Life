/* Member C: UI state never writes GameState fields. */
#include "ui_internal.h"
#include "evolution.h"
#include "stage1_glyphs.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
UiState g_ui;

static const char *failure(ActionCode c)
{
    switch(c) {
    case ACTION_NOT_ENOUGH_ATP:return "ATP 不足。";
    case ACTION_NOT_ENOUGH_BIOMASS:return "生物量不足。";
    case ACTION_NOT_ENOUGH_DNA:return "DNA 不足，先继续培养。";
    case ACTION_REQUIREMENT_NOT_MET:return "尚未满足前置条件。";
    default:return "当前操作不可用。";
    }
}
void ui_message(const char *s,bool error)
{
    snprintf(g_ui.message,sizeof g_ui.message,"%s",s);
    g_ui.error=error;g_ui.message_left=4;
}
void ui_init(void)
{
    memset(&g_ui,0,sizeof g_ui);
    g_ui.font=LoadFontEx("assets/fonts/ui_zh.ttf",40,STAGE1_GLYPHS,STAGE1_GLYPH_COUNT);
    SetTextureFilter(g_ui.font.texture,TEXTURE_FILTER_BILINEAR);
    g_ui.canvas=LoadRenderTexture(UI_W,UI_H);
    SetTextureFilter(g_ui.canvas.texture,TEXTURE_FILTER_BILINEAR);
    const char *paths[]={"assets/tex/morph/coccus.png","assets/tex/morph/rod.png","assets/tex/morph/eukaryote.png"};
    for(int i=0;i<3;i++){g_ui.organisms[i]=LoadTexture(paths[i]);SetTextureFilter(g_ui.organisms[i],TEXTURE_FILTER_BILINEAR);}
}
bool ui_update(const GameState *g,GameAction *action)
{
    g_ui.message_left=fmaxf(0,g_ui.message_left-GetFrameTime());
    int clicked=input_clicked();
    int kind=clicked>=0?g_ui.buttons[clicked].kind:0;
    int id=clicked>=0?g_ui.buttons[clicked].id:0;
    if(IsKeyPressed(KEY_ESCAPE)){
        if(g_ui.page!=PAGE_MAIN)g_ui.page=PAGE_MAIN;
        else g_ui.paused=!g_ui.paused;
        return false;
    }
    if(g_ui.page==PAGE_MAIN) {
        if(IsKeyPressed(KEY_SPACE))kind=BTN_COLLECT;
        if(IsKeyPressed(KEY_M))kind=BTN_MUTATION;
        if(IsKeyPressed(KEY_V))kind=BTN_SPECIATION;
        if(IsKeyPressed(KEY_F5))kind=BTN_SAVE;
        if(IsKeyPressed(KEY_F9))kind=BTN_LOAD;
        if(IsKeyPressed(KEY_P))kind=BTN_PAUSE;
    }
    *action=(GameAction){ACTION_CLICK_ATP,0,0,0};
    switch(kind) {
    case BTN_COLLECT: return !g_ui.paused;
    case BTN_UPGRADE: if(g_ui.paused)return false;action->type=ACTION_BUY_RUN_UPGRADE;action->target_id=id;return true;
    case BTN_MUTATION:g_ui.page=PAGE_MUTATION;action->type=ACTION_GENERATE_MUTATION_OFFER;return true;
    case BTN_CHOOSE:action->type=ACTION_CHOOSE_MUTATION;action->target_id=id;return true;
    case BTN_SPECIATION:g_ui.page=PAGE_SPECIATION;break;
    case BTN_EVOLVE:action->type=ACTION_SPECIATE;action->target_id=id;return true;
    case BTN_SAVE:g_ui.file_command=1;break;
    case BTN_LOAD:g_ui.file_command=2;break;
    case BTN_NEW:g_ui.page=PAGE_NEW_GAME;break;
    case BTN_CONFIRM_NEW:g_ui.file_command=3;g_ui.page=PAGE_MAIN;break;
    case BTN_PAUSE:g_ui.paused=!g_ui.paused;break;
    case BTN_BACK:case BTN_CANCEL_EXIT:g_ui.page=PAGE_MAIN;break;
    case BTN_CONFIRM_EXIT:g_ui.file_command=4;break;
    default:break;
    }
    (void)g;
    return false;
}
void ui_notify_result(const GameState *g,GameAction a,ActionResult r)
{
    if(r.code!=ACTION_OK){ui_message(failure(r.code),true);return;}
    if(a.type==ACTION_CHOOSE_MUTATION||a.type==ACTION_SPECIATE){g_ui.page=PAGE_MAIN;ui_message("已完成，继续观察生命的变化。",false);}
    (void)g;
}
int ui_file_command(void){int c=g_ui.file_command;g_ui.file_command=0;return c;}
bool ui_paused(void){return g_ui.paused||g_ui.page==PAGE_NEW_GAME||g_ui.page==PAGE_EXIT;}
void ui_set_page(int page){g_ui.page=page;}
bool ui_quit_requested(void){return g_ui.quit;}
void ui_request_exit(void){g_ui.page=PAGE_EXIT;}
void ui_render(const GameState *g,const ActionResult *r)
{
    BeginTextureMode(g_ui.canvas);screens_build(g);EndTextureMode();
    BeginDrawing();ClearBackground(BLACK);
    float scale=fminf((float)GetScreenWidth()/UI_W,(float)GetScreenHeight()/UI_H);
    DrawTexturePro(g_ui.canvas.texture,(Rectangle){0,0,UI_W,-UI_H},
        (Rectangle){(GetScreenWidth()-UI_W*scale)/2,(GetScreenHeight()-UI_H*scale)/2,UI_W*scale,UI_H*scale},
        (Vector2){0,0},0,WHITE);
    EndDrawing();(void)r;
}
void ui_capture(const GameState *g,const char *path)
{
    ui_render(g,NULL);
    Image im=LoadImageFromTexture(g_ui.canvas.texture);ImageFlipVertical(&im);
    ExportImage(im,path);UnloadImage(im);
}
void ui_shutdown(void)
{
    for(int i=0;i<3;i++)UnloadTexture(g_ui.organisms[i]);
    UnloadRenderTexture(g_ui.canvas);UnloadFont(g_ui.font);
}
