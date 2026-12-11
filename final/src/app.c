#include "release.h"
#include "app.h"
#include "ui.h"
#include "ui_internal.h"
#include "ui_adapter.h"
#include "game.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <time.h>

App g_app;
typedef struct { Rectangle rect; int id; bool enabled; } MenuButton;
static MenuButton buttons[48];static int button_count;

static void page(AppPage p) { g_app.page=p;g_app.focus=0;button_count=0;g_app.accumulator=0;g_app.autosave=0; }
bool app_playing(void) { return g_app.page==APP_GAME; }
bool app_shell(void) { return g_app.profile && g_app.page!=APP_GAME && !(g_app.page==APP_LIBRARY&&g_ui.overlay!=UI_OVL_NONE); }
static void message(const char *s){snprintf(g_app.message,sizeof g_app.message,"%s",s);}
void app_observe(const GameState *g) {
    UserProfile *p=g_app.profile;
    if(p&&g_app.loaded)p->career_dirty|=career_observe(&p->career,g);
}
void app_apply_settings(void) {
    UserSettings *s=&g_app.profile->settings;
    ui_apply_audio(s->master,s->music,s->sfx,s->muted!=0);
    ui_set_forced_ss(g_app.quality_override>=0?g_app.quality_override:s->quality);
    if((IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE)?1:0)!=s->fullscreen)ToggleBorderlessWindowed();
}
void app_init(UserProfile *p,int quality_override,bool cli_size) {
    memset(&g_app,0,sizeof g_app);g_app.profile=p;g_app.active=-1;g_app.selected=0;
    g_app.quality_override=quality_override;g_app.cli_size=cli_size;
    career_bind(&p->career);
    GameState g;
    for(int i=0;i<3;i++){char f[2048];profile_path(p,i,f,sizeof f);if(save_probe(f,&g)==SAVE_OK)p->career_dirty|=career_observe(&p->career,&g);}
    /* Scanning must not change the user's most recent slot. */
    profile_scan(p);
    if(!profile_flush(p))snprintf(p->notice,sizeof p->notice,"生涯或存档索引保存失败，原文件保留");
    app_apply_settings();message(p->notice);page(APP_HOME);
}
bool app_save(GameState *g) {
    if(!g_app.loaded)return profile_flush(g_app.profile);
    app_observe(g);
    bool ok=profile_save(g_app.profile,g_app.active,g);g_app.save_failed=!ok;
    message(ok?"进度与生涯已保存":"保存失败：请检查数据目录与磁盘空间，未保存的进度仍在内存中");
    return ok;
}
void app_advance(GameState *g,double seconds) {
    if(!app_playing()||!g_app.loaded||seconds<0)return;
    g_app.profile->slots[g_app.active].played+=seconds;
    g_app.accumulator+=seconds;if(g_app.accumulator>0.5)g_app.accumulator=0.5;
    while(g_app.accumulator>=0.1){game_update(g,0.1);app_observe(g);g_app.accumulator-=0.1;}
    g_app.autosave+=seconds;
    if(g_app.autosave>=15){app_save(g);g_app.autosave=0;}
    if(g_app.profile->career_dirty&&!profile_flush(g_app.profile))message("生涯保存失败：当前记录仍在内存中");
}
static void ask(int action,AppPage parent) { g_app.pending=action;g_app.confirm_parent=parent;page(APP_CONFIRM); }
static void leave(GameState *g,int action) {
    if(app_save(g)) {
        if(action==B_EXIT)g_app.quit=true;
        else {g_app.loaded=false;g_app.active=-1;ui_dismiss_overlay();page(APP_HOME);}
    } else {g_app.pending=action;page(APP_SAVE_ERROR);}
}
void app_request_close(GameState *g) { if(g_app.loaded)leave(g,B_EXIT);else g_app.quit=true; }
static void begin_name(bool rename) {
    g_app.rename=rename;
    snprintf(g_app.name,sizeof g_app.name,"%s",g_app.profile->slots[g_app.selected].name);
    page(APP_NAME);
}
static void load_selected(GameState *g) {
    if(!profile_load(g_app.profile,g_app.selected,g)){message("读取失败：原存档保留，可尝试恢复备份");return;}
    g_app.active=g_app.selected;g_app.loaded=true;g_app.save_failed=false;ui_session_reset(g);app_observe(g);profile_flush(g_app.profile);page(APP_GAME);
}
static void create_selected(GameState *g) {
    GameState candidate;game_init(&candidate);
    UserProfile *p=g_app.profile;SaveSlot previous=p->slots[g_app.selected];
    p->slots[g_app.selected].played=0;snprintf(p->slots[g_app.selected].name,97,"%s",g_app.name[0]?g_app.name:"生命旅程");
    p->career_dirty|=career_observe(&p->career,&candidate);
    if(!profile_save(p,g_app.selected,&candidate)){p->slots[g_app.selected]=previous;message("创建失败，请检查数据目录；未进入新游戏");page(APP_SLOTS);return;}
    *g=candidate;g_app.active=g_app.selected;g_app.loaded=true;g_app.save_failed=false;ui_session_reset(g);message("");page(APP_GAME);
}
static void settings_changed(void) {
    app_apply_settings();
    if(!profile_save_settings(g_app.profile))message("设置保存失败：当前会话已生效，原配置保留");else message("设置已保存");
}
void app_command(GameState *g,int id) {
    UserProfile *p=g_app.profile;
    if(id>=B_SLOT1&&id<=B_SLOT3){g_app.selected=id-B_SLOT1;return;}
    switch(id) {
    case B_CONTINUE: {
        int i=p->recent;
        if(i<0||p->slots[i].status!=SAVE_OK)for(i=0;i<3;i++)if(p->slots[i].status==SAVE_OK)break;
        if(i<3){g_app.selected=i;load_selected(g);}break;
    }
    case B_NEW:g_app.new_mode=true;profile_scan(p);page(APP_SLOTS);break;
    case B_SLOTS:g_app.new_mode=false;profile_scan(p);page(APP_SLOTS);break;
    case B_LIBRARY:g_app.return_page=g_app.page;page(APP_LIBRARY);break;
    case B_SPECIES:g_ui.overlay=UI_OVL_CODEX;g_ui.codex_tab=0;g_ui.codex_page=0;break;
    case B_ACHIEVEMENTS:g_ui.overlay=UI_OVL_ACHIEVEMENT;g_ui.codex_page=0;break;
    case B_SETTINGS:g_app.settings_parent=g_app.page;page(APP_SETTINGS);break;
    case B_HELP:g_app.return_page=g_app.page;page(APP_HELP);break;
    case B_CREDITS:g_app.return_page=g_app.page;page(APP_CREDITS);break;
    case B_EXIT:if(g_app.loaded)leave(g,B_EXIT);else g_app.quit=true;break;
    case B_HOME:leave(g,B_HOME);break;
    case B_RESUME:page(APP_GAME);break;
    case B_SAVE:if(app_save(g)&&g_app.page==APP_SAVE_ERROR)leave(g,g_app.pending);break;
    case B_LOAD:if(g_app.new_mode)begin_name(false);else load_selected(g);break;
    case B_RENAME:begin_name(true);break;
    case B_DELETE:ask(B_DELETE,APP_SLOTS);break;
    case B_RESTORE:ask(B_RESTORE,APP_SLOTS);break;
    case B_NAME_OK:
        if(g_app.rename){snprintf(p->slots[g_app.selected].name,97,"%s",g_app.name[0]?g_app.name:"生命旅程");p->metadata_dirty=true;message(profile_flush(p)?"名称已保存":"名称保存失败");page(APP_SLOTS);}
        else if(p->slots[g_app.selected].exists||p->slots[g_app.selected].backup)ask(B_NAME_OK,APP_NAME);
        else create_selected(g);
        break;
    case B_YES:
        if(g_app.page==APP_SAVE_ERROR){if(g_app.pending==B_EXIT)g_app.quit=true;else {g_app.loaded=false;g_app.save_failed=false;page(APP_HOME);}break;}
        if(g_app.pending==B_NAME_OK)create_selected(g);
        else {bool ok=g_app.pending==B_DELETE?profile_delete(p,g_app.selected):profile_restore(p,g_app.selected);message(ok?"操作完成，生涯记录保留":"操作失败，原记录保留");page(APP_SLOTS);}break;
    case B_NO:page(g_app.page==APP_SAVE_ERROR?APP_PAUSE:g_app.confirm_parent);break;
    case B_BACK:
        if(g_app.page==APP_SETTINGS)page(g_app.settings_parent);
        else if(g_app.page==APP_NAME)page(APP_SLOTS);
        else if(g_app.page==APP_SLOTS)page(APP_HOME);
        else page(g_app.return_page);
        break;
    case B_SOUND_TAB:g_app.settings_tab=0;g_app.focus=0;break;
    case B_DISPLAY_TAB:g_app.settings_tab=1;g_app.focus=0;break;
    case B_DEFAULTS:profile_settings_default(&p->settings);if(!g_app.cli_size)SetWindowSize(1600,900);settings_changed();break;
    case B_MUTE:p->settings.muted=!p->settings.muted;settings_changed();break;
    case B_FULLSCREEN:p->settings.fullscreen=!p->settings.fullscreen;settings_changed();break;
    case B_QUALITY:p->settings.quality=(p->settings.quality+1)%4;settings_changed();break;
    default: {
        int *value=NULL,delta=0;
        if(id==B_MASTER_MINUS||id==B_MASTER_PLUS)value=&p->settings.master;
        if(id==B_MUSIC_MINUS||id==B_MUSIC_PLUS)value=&p->settings.music;
        if(id==B_SFX_MINUS||id==B_SFX_PLUS)value=&p->settings.sfx;
        if(value){delta=(id==B_MASTER_PLUS||id==B_MUSIC_PLUS||id==B_SFX_PLUS)?5:-5;*value+=delta;if(*value<0)*value=0;if(*value>100)*value=100;settings_changed();}
    }break;
    }
}
void app_tick(GameState *g) {
    input_begin_frame();
    UserProfile *p=g_app.profile;
    if(input_key_pressed(KEY_F2)){p->settings.muted=!p->settings.muted;settings_changed();}
    if(input_key_pressed(KEY_F11)){p->settings.fullscreen=!p->settings.fullscreen;settings_changed();}
    if(!g_app.cli_size&&!IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE)&&IsWindowResized()) {
        p->settings.width=GetScreenWidth();p->settings.height=GetScreenHeight();
        if(!profile_save_settings(p))message("窗口设置保存失败");
    }
    if(g_app.page==APP_GAME) {
        if(g_ui.overlay==UI_OVL_NONE && (input_key_pressed(KEY_ESCAPE)||(IsMouseButtonPressed(MOUSE_BUTTON_LEFT)&&CheckCollisionPointRec(input_mouse_virtual(),(Rectangle){1168,678,96,30}))))page(APP_PAUSE);
        return;
    }
    if(g_app.page==APP_LIBRARY&&g_ui.overlay!=UI_OVL_NONE) {
        GameAction ignored;ui_update(g,&ignored);return;
    }
    if(g_app.page==APP_NAME) {
        int cp;
        while((cp=GetCharPressed())>0)if(cp>=32&&cp!=127){int n=0;const char *u=CodepointToUTF8(cp,&n);size_t len=strlen(g_app.name);if(GetCodepointCount(g_app.name)<24&&len+(size_t)n<sizeof g_app.name){strncat(g_app.name,u,(size_t)n);ui_font_ensure(g_app.name);}}
        if(input_key_pressed(KEY_BACKSPACE)){size_t n=strlen(g_app.name);if(n){do {n--;}while(n>0&&((unsigned char)g_app.name[n]&0xc0)==0x80);g_app.name[n]=0;}}
    }
    if(input_key_pressed(KEY_ESCAPE)) {
        if(g_app.page==APP_PAUSE)page(APP_GAME);
        else if(g_app.page==APP_CONFIRM||g_app.page==APP_SAVE_ERROR)app_command(g,B_NO);
        else if(g_app.page!=APP_HOME)app_command(g,B_BACK);
        return;
    }
    if(g_app.page==APP_SETTINGS&&!g_app.settings_tab&&IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
        Vector2 m=input_mouse_virtual();
        for(int i=0;i<3;i++)if(CheckCollisionPointRec(m,(Rectangle){400,245+i*75,350,42})) {
            int v=(int)roundf((m.x-400)/3.5f);if(v<0)v=0;if(v>100)v=100;
            int *values[]={&p->settings.master,&p->settings.music,&p->settings.sfx};
            if(*values[i]!=v){*values[i]=v;settings_changed();}
            return;
        }
    }
    if(button_count<=0)return;
    if(input_key_pressed(KEY_DOWN)||input_key_pressed(KEY_RIGHT)||input_key_pressed(KEY_TAB))g_app.focus=(g_app.focus+1)%button_count;
    if(input_key_pressed(KEY_UP)||input_key_pressed(KEY_LEFT))g_app.focus=(g_app.focus+button_count-1)%button_count;
    if(g_app.focus>=button_count)g_app.focus=0;
    int id=0;
    if(input_key_pressed(KEY_ENTER)&&buttons[g_app.focus].enabled)id=buttons[g_app.focus].id;
    if(IsMouseButtonPressed(MOUSE_BUTTON_LEFT))for(int i=0;i<button_count;i++)if(buttons[i].enabled&&CheckCollisionPointRec(input_mouse_virtual(),buttons[i].rect)){id=buttons[i].id;break;}
    if(id)app_command(g,id);
}
static void button(int id,const char *label,float x,float y,float w,bool enabled) {
    Rectangle r={x,y,w,42};int index=button_count;
    if(button_count<48)buttons[button_count++]=(MenuButton){r,id,enabled};
    bool selected=(id==B_SOUND_TAB&&!g_app.settings_tab)||(id==B_DISPLAY_TAB&&g_app.settings_tab);
    bool hot=enabled&&(selected||g_app.focus==index||CheckCollisionPointRec(input_mouse_virtual(),r));
    ui_panel(r,9,Fade(hot?COL_TEAL:COL_PANEL,hot?0.24f:0.9f),Fade(hot?COL_TEAL:COL_LINE,enabled?0.8f:0.25f));
    ui_text_center(label,x+w/2,y+11,18,enabled?COL_TEXT:COL_FAINT);
}
static void title(const char *s,const char *sub) {
    ui_text_strong(s,88,68,32,COL_TEXT);ui_text(sub,90,114,16,COL_DIM);
}
static void slot_summary(int i,float x,float y) {
    SaveSlot *s=&g_app.profile->slots[i];char line[200],date[64]="尚未保存";
    ui_clip_begin((Rectangle){x,y,1160-x,30});ui_text(s->name,x,y,22,COL_TEXT);ui_clip_end();
    if(s->status==SAVE_OK) {
        snprintf(line,sizeof line,"纪元 %d · %s",s->era,ua_species_name(s->species));ui_text(line,x,y+36,16,COL_TEAL);
        time_t t=(time_t)s->saved;struct tm *tm=localtime(&t);if(tm)strftime(date,sizeof date,"%Y-%m-%d %H:%M",tm);
        snprintf(line,sizeof line,"游玩 %.0f 分钟 · %s",s->played/60,date);ui_text(line,x,y+65,14,COL_DIM);
    } else ui_text(s->exists?(s->status==SAVE_BAD_VERSION?"版本不兼容 · 原件保留":"存档损坏或不可读 · 原件保留"):"空槽位 · 从原始细胞开始",x,y+40,16,COL_DIM);
}
static void petri(void) {
    float t=g_ui.time;Vector2 c={910,410};
    ui_glow(c,240,COL_TEAL,0.11f);DrawCircleLinesV(c,165,Fade(COL_TEAL,0.45f));DrawCircleLinesV(c,155,Fade(COL_TEAL,0.12f));
    for(int i=0;i<18;i++) {float a=i*2.39996f+t*0.06f,r=35+sqrtf((float)i)*26;Vector2 v={c.x+cosf(a)*r,c.y+sinf(a)*r*0.78f};
        ui_glow(v,16+4*sinf(t+i),i%3?COL_TEAL:COL_ATP,0.32f);DrawCircleV(v,5+(i%4),Fade(COL_TEAL,0.7f));}
    ui_text_center("从一粒微光，走向生命的万千可能",910,604,18,COL_DIM);
}
static void volume(const char *name,int value,float y,int minus,int plus) {
    char label[80];snprintf(label,sizeof label,"%s   %d%%",name,value);ui_text(label,126,y+12,20,COL_TEXT);
    ui_bar((Rectangle){400,y+17,350,10},value/100.0f,COL_TEAL,Fade(COL_LINE,0.4f));
    button(minus,"-",800,y,52,true);button(plus,"+",864,y,52,true);
}
void app_draw_hud(void) {
    ui_panel((Rectangle){1168,678,96,30},7,Fade(COL_PANEL,0.95f),COL_LINE);ui_text_center("菜单 Esc",1216,686,14,COL_TEXT);
    if(g_app.save_failed)ui_text("保存失败：进度仍在内存，请打开菜单重试保存",24,650,14,COL_ATP);
    else if(g_app.message[0])ui_text(g_app.message,24,650,14,COL_ATP);
}
void app_draw(void) {
    UserProfile *p=g_app.profile;button_count=0;
    ui_panel((Rectangle){52,32,1176,620},18,Fade(COL_BG_DEEP,0.86f),Fade(COL_LINE,0.5f));
    switch(g_app.page) {
    case APP_HOME: {
        title("生命之树","TREE OF LIFE  /  EVOLUTION & LEGACY");petri();
        const char *labels[]={"继续游戏","新游戏","存档管理","图鉴与成就","设置","玩法说明","制作人员","退出"};
        bool valid=false;for(int i=0;i<3;i++)if(p->slots[i].status==SAVE_OK)valid=true;
        if(!valid&&g_app.focus==0)g_app.focus=1;
        for(int i=0;i<8;i++)button(B_CONTINUE+i,labels[i],90,166+i*55,320,i!=0||valid);
        int r=p->recent;if(r>=0&&p->slots[r].status==SAVE_OK)slot_summary(r,600,170);
        if(!valid)ui_text("选择「新游戏」，开启第一段生命旅程",600,190,18,COL_TEAL);
        break;
    }
    case APP_SLOTS:
        title(g_app.new_mode?"开启新的生命旅程":"存档管理","三个独立进度 · 图鉴与成就共享 · 删除进度不会清除生涯");
        for(int i=0;i<3;i++) {
            float y=164+i*123;button(B_SLOT1+i,g_app.selected==i?"已选择":"选择",90,y,112,true);
            slot_summary(i,234,y+3);
            if(p->slots[i].backup)ui_text("有效备份可恢复",940,y+42,14,COL_TEAL);
        }
        button(B_LOAD,g_app.new_mode?"新建此槽":"载入",90,558,180,g_app.new_mode||p->slots[g_app.selected].status==SAVE_OK);
        button(B_RENAME,"重命名",286,558,150,p->slots[g_app.selected].exists);
        button(B_RESTORE,"恢复备份",452,558,170,p->slots[g_app.selected].backup);
        button(B_DELETE,"删除",638,558,130,p->slots[g_app.selected].exists||p->slots[g_app.selected].backup);
        button(B_BACK,"返回",978,558,160,true);break;
    case APP_NAME:
        title(g_app.rename?"为旅程命名":"新游戏","输入名称（最多 24 个字）· 新游戏重置此槽资源与升级，保留共享生涯");
        ui_panel((Rectangle){120,220,950,70},10,COL_PANEL,COL_TEAL);ui_clip_begin((Rectangle){140,230,920,46});ui_text(g_app.name,145,242,24,COL_TEXT);ui_clip_end();
        ui_text("直接输入文字；Backspace 删除；Enter 确定",124,320,18,COL_DIM);
        button(B_NAME_OK,"确定",120,430,220,true);button(B_BACK,"取消",370,430,180,true);break;
    case APP_PAUSE:
        title("旅程已暂停","资源、危机与奖励计时已停止");
        button(B_RESUME,"继续游戏",110,174,330,true);button(B_SAVE,"保存游戏",110,234,330,true);
        button(B_SETTINGS,"设置",110,294,330,true);button(B_HELP,"玩法说明",110,354,330,true);
        button(B_HOME,"保存并返回主菜单",110,414,330,true);button(B_EXIT,"保存并退出",110,474,330,true);
        slot_summary(g_app.active,600,160);petri();break;
    case APP_SETTINGS: {
        title("设置","即时生效 · 同一电脑上的游戏版本共享设置");
        button(B_SOUND_TAB,"声音",110,160,180,true);button(B_DISPLAY_TAB,"显示",310,160,180,true);
        UserSettings *s=&p->settings;
        if(!g_app.settings_tab){volume("总音量",s->master,245,B_MASTER_MINUS,B_MASTER_PLUS);volume("背景音乐",s->music,320,B_MUSIC_MINUS,B_MUSIC_PLUS);volume("交互音效",s->sfx,395,B_SFX_MINUS,B_SFX_PLUS);button(B_MUTE,s->muted?"静音：开 · F2":"静音：关 · F2",120,470,470,true);}
        else {button(B_FULLSCREEN,s->fullscreen?"显示：无边框全屏 · F11":"显示：窗口 · F11",120,255,550,true);
            const char *q[]={"自动","低 · SS 1","中 · SS 2","高 · SS 3"};char text[100];snprintf(text,sizeof text,"画质：%s",q[s->quality]);button(B_QUALITY,text,120,335,550,true);
            ui_text(g_app.quality_override>=0?"本次启动使用命令行画质覆盖；设置在下次普通启动生效":"画质控制超采样清晰度；自动根据窗口尺寸选择",124,410,16,COL_DIM);}
        /* v32：两颗底部按钮原先按文字自适应（230 / 180），右边界差 50px。
         * 统一 220 宽、右边界仍停在 1098，与显示页同一组坐标。 */
        button(B_DEFAULTS,"恢复默认设置",646,558,220,true);button(B_BACK,"返回",878,558,220,true);break;
    }
    case APP_LIBRARY:
        title("生命的收藏","跨存档共享 · 已发现图鉴与已解锁成就永久保留");petri();
        button(B_SPECIES,"查看图鉴",110,220,330,true);button(B_ACHIEVEMENTS,"查看成就",110,290,330,true);button(B_BACK,"返回",110,480,220,true);break;
    case APP_CONFIRM:
        title("确认操作","此操作需要你的确认");slot_summary(g_app.selected,120,200);
        ui_text(g_app.pending==B_DELETE?"删除该槽的进度与备份；共享图鉴与成就保留。":g_app.pending==B_RESTORE?"用最近有效备份恢复该槽，当前文件另行保留。":"覆盖该槽并从头开始；共享图鉴与成就保留。",120,340,20,COL_ATP);
        button(B_NO,"取消",120,460,220,true);button(B_YES,"确认",380,460,220,true);break;
    case APP_SAVE_ERROR:
        title("尚未成功保存","未保存进度仍在内存中，建议重试");
        ui_text("检查磁盘空间与数据目录权限，再尝试保存。",120,230,20,COL_TEXT);
        button(B_SAVE,"重试保存",120,340,240,true);button(B_NO,"返回暂停菜单",120,410,240,true);
        /* v32：这颗原来摆在右下角 (650,470)、宽 390，和左边两颗完全不在一条线上，
         * 看起来像漏排。三颗同列、同宽后，"重试 / 返回 / 放弃" 才读成一个决策序列。
         * 文案 10 字 × 18px = 180 < 240，放得下，不必缩写。 */
        button(B_YES,"放弃未保存进度并离开",120,480,240,true);break;
    case APP_HELP:
        title("玩法说明","从原始细胞出发，探索不同的生命路线");
        {const char *lines[]={"点击培养皿获取 ATP；用资源提升产能与种群容量。","通过突变与分化推进主谱系，也可以维持旁支。","留意环境危机和限时奖励；进入新纪元获取传承资源。","图鉴与成就跨存档共享，资源和升级分别保存在三个槽位。","Esc 打开暂停菜单；F2 静音；F11 切换全屏。","空格采集；M 突变；V 分化；C 图鉴；T 进化树；A 成就；B 奖励。"};
        for(int i=0;i<6;i++)ui_text(lines[i],110,192+i*53,20,i==4?COL_TEAL:COL_TEXT);}
        button(B_BACK,"返回",110,558,220,true);break;
    case APP_CREDITS:
        title("制作人员","Tree of Life · C 团队项目 · " TOL_PRODUCT_VERSION);
        ui_text("A · 游戏控制与资源经济",120,210,24,COL_TEXT);ui_text("B · 进化规则、内容与数值",120,275,24,COL_TEXT);
        ui_text("C · 界面、视觉与交互音频",120,340,24,COL_TEXT);ui_text("使用 raylib 5.5 · 感谢每一位参与开发与试玩的伙伴",120,430,18,COL_DIM);
        button(B_BACK,"返回",110,558,220,true);break;
    default:break;
    }
    if(g_app.save_failed)ui_text("保存失败：请重试，或明确放弃未保存进度后离开",64,672,14,COL_ATP);
    else if(g_app.message[0])ui_text(g_app.message,64,672,14,COL_ATP);
    ui_text_right("生命之树  /  " TOL_PRODUCT_VERSION,1210,637,12,COL_FAINT);
}
void app_capture_pages(const GameState *game) {
    App saved=g_app;SaveSlot slots[3];memcpy(slots,g_app.profile->slots,sizeof slots);
    const AppPage pages[]={APP_HOME,APP_SLOTS,APP_SETTINGS,APP_PAUSE,APP_SAVE_ERROR,APP_SETTINGS};
    const char *names[]={"shot_13_start.png","shot_13b_saves.png","shot_13c_settings.png","shot_13d_pause.png","shot_13e_save_error.png","shot_13f_display.png"};
    for(int i=0;i<6;i++){
        if(i==1){SaveSlot *slot=&g_app.profile->slots[0];slot->exists=true;slot->status=SAVE_OK;slot->era=1;slot->species=0;slot->played=1500;slot->saved=(int64_t)time(NULL);slot->backup=true;}
        page(pages[i]);g_app.active=0;g_app.settings_tab=i==5;ui_debug_capture(game,names[i]);
    }
    memcpy(g_app.profile->slots,slots,sizeof slots);g_app=saved;
}
