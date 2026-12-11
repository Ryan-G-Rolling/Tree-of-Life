#include "app.h"
#include "user_io.h"
#include "game.h"
#include "ui_adapter.h"
#include <time.h>
#include "achievements.h"
#include <assert.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

static void corrupt(const char *f) { FILE *s=user_open(f,"wb");assert(s);fputs("damaged",s);assert(fclose(s)==0); }
int main(void) {
    char root[256];
#ifdef _WIN32
    snprintf(root,sizeof root,"build/profile-test-%lu-中文",(unsigned long)GetCurrentProcessId());
#else
    snprintf(root,sizeof root,"build/profile-test-%lu-中文",(unsigned long)time(NULL));
#endif
    UserProfile p;assert(profile_init(&p,root));GameState g,fresh,read;game_init(&g);fresh=g;
    app_init(&p,-1,false);assert(g_app.page==APP_HOME);assert(p.recent==-1);
    app_advance(&g,120);assert(memcmp(&g,&fresh,sizeof g)==0);assert(!p.slots[0].exists);
    app_command(&g,B_NEW);assert(g_app.page==APP_SLOTS);app_command(&g,B_LOAD);assert(g_app.page==APP_NAME);
    strcpy(g_app.name,"测试生命");app_command(&g,B_NAME_OK);assert(app_playing());assert(p.slots[0].exists);
    app_advance(&g,0.2);assert(g.run.elapsed_time>fresh.run.elapsed_time);
    assert(p.slots[0].played==0.2);
    g_app.page=APP_PAUSE;GameState paused=g;
    for(int page=APP_PAUSE;page<=APP_SAVE_ERROR;page++){g_app.page=(AppPage)page;app_advance(&g,120);assert(memcmp(&g,&paused,sizeof g)==0);}
    g_app.page=APP_PAUSE;app_command(&g,B_SETTINGS);assert(g_app.page==APP_SETTINGS);
    app_command(&g,B_MASTER_MINUS);assert(p.settings.master==95);app_command(&g,B_BACK);assert(g_app.page==APP_PAUSE);
    app_command(&g,B_RESUME);assert(app_playing());app_advance(&g,0.1);assert(g.run.elapsed_time<paused.run.elapsed_time+0.2);
    /* Career union and per-slot resources are independent. */
    g.legacy.codex_species[1]=true;g.legacy.codex_species[2]=true;g.legacy.codex_species[3]=true;
    g.run.buff_collected=5;p.career_dirty|=career_observe(&p.career,&g);assert(p.career_dirty);assert(app_save(&g));
    app_command(&g,B_HOME);assert(g_app.page==APP_HOME);
    app_command(&g,B_NEW);app_command(&g,B_SLOT2);app_command(&g,B_LOAD);app_command(&g,B_NAME_OK);
    assert(app_playing()&&g_app.active==1);assert(g.run.atp==fresh.run.atp);assert(!g.legacy.codex_species[1]);
    assert(career_species_known(&g,1));assert(ua_achievement_unlocked(&g,2));
    g.run.buff_collected=6;p.career_dirty|=career_observe(&p.career,&g);career_bind(&p.career);
    int buffs=-1,stage=-1;
    for(int i=0;i<ACHIEVEMENT_COUNT;i++){if(kAchievementTable[i].metric==ACH_M_BUFFS)buffs=i;if(kAchievementTable[i].metric==ACH_M_STAGE)stage=i;}
    assert(ua_achievement_progress(&g,buffs)==6); /* 5 + 6 must not become 11. */
    g.run.buff_collected=10;p.career_dirty|=career_observe(&p.career,&g);g.run.buff_collected=0;g.run.era++;
    assert(ua_achievement_unlocked(&g,buffs));
    GameState capped=g;capped.run.active_species[0].species_id=8; /* use a real stage-cap species below */
    for(int i=0;i<SPECIES_COUNT;i++)if(ua_species_stage(i)==ua_era_stage_cap(&g)){capped.run.active_species[0].species_id=i;break;}
    p.career_dirty|=career_observe(&p.career,&capped);assert(ua_achievement_unlocked(&g,stage));
    g.run.era--;assert(app_save(&g));
    /* Confirmations cancel without touching the slot or career. */
    app_command(&g,B_HOME);app_command(&g,B_NEW);app_command(&g,B_SLOT1);app_command(&g,B_LOAD);app_command(&g,B_NAME_OK);
    assert(g_app.page==APP_CONFIRM);app_command(&g,B_NO);assert(g_app.page==APP_NAME);
    assert(profile_load(&p,0,&read)&&read.legacy.codex_species[1]);
    app_command(&g,B_BACK);g_app.new_mode=false;app_command(&g,B_DELETE);app_command(&g,B_NO);assert(p.slots[0].exists);
    /* Valid backup survives a corrupt primary and restores in Unicode paths. */
    assert(profile_save(&p,0,&fresh));char f[2048],bak[2056];profile_path(&p,0,f,sizeof f);snprintf(bak,sizeof bak,"%s.bak",f);
    assert(save_read(bak,&read)==SAVE_OK);corrupt(f);profile_scan(&p);assert(p.slots[0].exists&&p.slots[0].status!=SAVE_OK&&p.slots[0].backup);
    assert(!profile_load(&p,0,&read));assert(profile_restore(&p,0));assert(profile_load(&p,0,&read));
    assert(profile_flush(&p));
    UserProfile restarted;assert(profile_init(&restarted,root));career_bind(&restarted.career);
    assert(restarted.settings.master==95);assert(restarted.career.species[1]);assert(ua_achievement_unlocked(&fresh,buffs));
    assert(profile_delete(&restarted,0));assert(restarted.career.species[1]);
    assert(!restarted.slots[0].exists&&!restarted.slots[0].backup);
    /* Failed saves stay in the pause flow; explicit discard is separate. */
    app_init(&p,-1,false);g_app.loaded=true;g_app.active=1;g_app.page=APP_PAUSE;
    char realroot[PROFILE_PATH_MAX];strcpy(realroot,p.root);strcpy(p.root,"build/missing-parent/no-data");
    app_command(&g,B_HOME);assert(g_app.page==APP_SAVE_ERROR&&g_app.loaded&&!g_app.quit&&g_app.save_failed);
    app_command(&g,B_NO);assert(g_app.page==APP_PAUSE&&g_app.loaded);strcpy(p.root,realroot);assert(app_save(&g)&&!g_app.save_failed);
    /* Checksum corruption: fallback reads backup; no backup blocks destructive rewrites. */
    p.settings.master=80;assert(profile_save_settings(&p));p.settings.master=70;assert(profile_save_settings(&p));
    snprintf(f,sizeof f,"%s/settings.dat",root);corrupt(f);assert(profile_init(&restarted,root));assert(restarted.settings.master==80);
    snprintf(bak,sizeof bak,"%s.bak",f);user_remove(bak);assert(profile_init(&restarted,root));assert(restarted.settings_blocked);assert(!profile_save_settings(&restarted));
    /* Import is content-deduplicated and does not alter original files. */
    char legacy[512];snprintf(legacy,sizeof legacy,"%s/legacy",root);assert(user_mkdir(legacy));
    snprintf(f,sizeof f,"%s/saves",legacy);assert(user_mkdir(f));snprintf(f,sizeof f,"%s/saves/treeoflife-v8.sav",legacy);assert(save_write(f,&fresh)==SAVE_OK);
    profile_import(&p,legacy);int imported=p.imported_count;assert(imported==1);profile_import(&p,legacy);assert(p.imported_count==imported);assert(save_read(f,&read)==SAVE_OK);
    p.settings.master=-5;p.settings.music=42;p.settings.quality=99;
    assert(profile_save_settings(&p));assert(profile_init(&restarted,root));
    assert(restarted.settings.master==100&&restarted.settings.music==42&&restarted.settings.quality==0);
    assert(profile_save(&p,2,&fresh));profile_path(&p,2,f,sizeof f);
    FILE *version=user_open(f,"r+b");assert(version);assert(fseek(version,8,SEEK_SET)==0);
    unsigned int unsupported=1;assert(fwrite(&unsupported,sizeof unsupported,1,version)==1);fclose(version);
    profile_scan(&p);assert(p.slots[2].status==SAVE_BAD_VERSION);
    app_init(&p,-1,false);app_command(&g,B_SLOTS);app_command(&g,B_SLOT3);GameState before_bad=g;
    app_command(&g,B_LOAD);assert(g_app.page==APP_SLOTS&&!g_app.loaded);assert(memcmp(&g,&before_bad,sizeof g)==0);
    assert(save_read(f,&read)==SAVE_BAD_VERSION);
    for(int i=0;i<p.career.count;i++)if(p.career.entries[i].id!=999)p.career.entries[i].unlocked=1;
    p.career_dirty|=career_observe(&p.career,&fresh);career_bind(&p.career);
    assert(ua_achievement_unlocked(&fresh,ACHIEVEMENT_PLATINUM_INDEX));
    career_bind(NULL);
    printf("Application: slots, confirmations, career, pause, settings, Unicode paths, backups, corruption, failed saves and import passed\n");
    printf("Fixture: %s\n",root);return 0;
}

