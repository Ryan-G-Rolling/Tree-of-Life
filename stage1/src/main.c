/* Member C entry: input -> A action -> A fixed-step update -> read-only rendering. */
#include "raylib.h"
#include "ui_internal.h"
#include "game.h"
#include "save.h"
#include <stdio.h>
#include <string.h>

static const char *save_message(SaveResult r)
{
    switch(r){
    case SAVE_BAD_VERSION:return "存档版本不兼容，当前进度未改变。";
    case SAVE_INVALID_DATA:return "存档内容无效，当前进度未改变。";
    default:return "读写失败，请检查目录权限或是否已有存档。";
    }
}
int main(int argc,char **argv)
{
    ChangeDirectory(GetApplicationDirectory());
    bool shot=argc>1&&strcmp(argv[1],"--shot")==0;
    bool smoke=argc>1&&strcmp(argv[1],"--smoke")==0;
    SetConfigFlags(FLAG_WINDOW_RESIZABLE|FLAG_VSYNC_HINT);
    InitWindow(UI_W,UI_H,"Tree of Life - Stage 1");
    if(!IsWindowReady())return 1;
    SetWindowMinSize(800,450);SetTargetFPS(60);SetExitKey(KEY_NULL);
    GameState g;game_init(&g);ui_init();
    if(shot){
        MakeDirectory("screens");ui_capture(&g,"screens/01-main.png");
        game_apply_action(&g,(GameAction){ACTION_GENERATE_MUTATION_OFFER,0,0,0});
        ui_set_page(PAGE_MUTATION);ui_capture(&g,"screens/02-mutation.png");
        ui_set_page(PAGE_SPECIATION);ui_capture(&g,"screens/03-speciation.png");
        ui_set_page(PAGE_NEW_GAME);ui_capture(&g,"screens/04-confirm.png");
        ui_shutdown();CloseWindow();return 0;
    }
    const char *file="saves/stage1.sav";
    /* Isolated QA never reads or writes the user's normal stage-one slot. */
    if(smoke)file="build/smoke.sav";
    if(FileExists(file)){
        SaveResult r=save_read(file,&g);
        ui_message(r==SAVE_OK?"已恢复第一阶段存档。":save_message(r),r!=SAVE_OK);
    }
    int frames=0;
    while(!ui_quit_requested()){
        if(WindowShouldClose())ui_request_exit();
        GameAction action;
        if(ui_update(&g,&action)){
            ActionResult result=game_apply_action(&g,action);
            ui_notify_result(&g,action,result);
        }
        int command=ui_file_command();
        if(command==1||command==4){
            MakeDirectory(smoke?"build":"saves");
            SaveResult r=save_write(file,&g);
            ui_message(r==SAVE_OK?"进度已保存。":save_message(r),r!=SAVE_OK);
            if(r==SAVE_OK&&command==4)break;
        }else if(command==2){
            SaveResult r=save_read(file,&g);
            ui_message(r==SAVE_OK?"读档成功。":save_message(r),r!=SAVE_OK);
        }else if(command==3){game_init(&g);ui_message("已开始新的培养过程。",false);}
        if(!ui_paused())game_update(&g,(double)GetFrameTime());
        ui_render(&g,NULL);
        if(smoke&&++frames==120)break;
    }
    ui_shutdown();CloseWindow();return 0;
}
