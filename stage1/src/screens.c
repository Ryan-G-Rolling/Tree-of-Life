/* Member C: read-only pages; all game changes are GameActions submitted to A. */
#include "ui_internal.h"
#include "economy.h"
#include "evolution.h"
#include "environment.h"
#include "team.h"
#include <math.h>
#include <stdio.h>

static void resource(float x,const char *name,double value,double rate,Color color)
{
    char b[96];
    ui_panel((Rectangle){x,89,389,78});
    ui_text(name,x+16,101,17,color);
    snprintf(b,sizeof b,"%.1f",value);ui_text(b,x+16,126,26,COL_TEXT);
    snprintf(b,sizeof b,"+ %.2f / 秒",rate);ui_text(b,x+224,132,16,COL_DIM);
}

static void main_page(const GameState *g)
{
    char b[256];
    const SpeciesState *sp=&g->run.active_species[0];
    SpeciesRates rates=evolution_calculate_species_rates(g,0);
    resource(28,"ATP",g->run.atp,rates.atp_per_second,COL_ATP);
    resource(445,"生物量",g->run.biomass,rates.biomass_per_second,COL_BIOMASS);
    resource(862,"DNA",g->run.dna,rates.dna_per_second,COL_DNA);
    ui_panel((Rectangle){28,187,300,360});
    ui_text("机能升级",46,205,24,COL_ACCENT);
    const char *names[]={"代谢效率","繁殖能力","基因组复制"};
    for(int i=0;i<3;i++) {
        int lv=g->run.run_upgrade_levels[i];
        double cost=economy_upgrade_cost(g,(RunUpgradeType)i,lv);
        snprintf(b,sizeof b,"%s   Lv.%d",names[i],lv);ui_text(b,46,252+i*91,19,COL_TEXT);
        snprintf(b,sizeof b,"%.0f %s",cost,i==2?"生物量":"ATP");
        ui_text(b,46,279+i*91,16,i==2?COL_BIOMASS:COL_ATP);
        ui_button((Rectangle){213,270+i*91,95,38},BTN_UPGRADE,i,
                  (i==2?g->run.biomass:g->run.atp)>=cost,"升级");
    }
    ui_panel((Rectangle){348,187,570,360});
    ui_text("生命培养皿",369,205,20,COL_DIM);
    Vector2 center={633,354};
    for(int r=150;r>125;r-=7)DrawCircleLines((int)center.x,(int)center.y,(float)r,
                                               Fade(COL_TEAL,(float)(154-r)/110));
    DrawCircleLines(633,354,122,Fade(COL_TEAL,0.18f));
    int image=sp->species_id==0?0:(sp->species_id<3?1:2);
    Texture2D tex=g_ui.organisms[image];
    float pulse=1.0f+0.018f*sinf((float)GetTime()*1.6f);
    float size=245*pulse;
    if(IsTextureValid(tex))DrawTexturePro(tex,(Rectangle){0,0,(float)tex.width,(float)tex.height},
        (Rectangle){center.x-size/2,center.y-size/2,size,size},(Vector2){0,0},0,WHITE);
    else DrawCircleV(center,70,Fade(COL_TEAL,0.7f));
    ui_text(species_name(sp->species_id),369,491,22,COL_TEXT);
    snprintf(b,sizeof b,"种群 %.1f / %.1f",sp->population,rates.final_population_cap);
    ui_text(b,369,523,16,COL_DIM);
    ui_panel((Rectangle){938,187,313,360});
    ui_text("环境观察",956,205,24,COL_ACCENT);
    int env=g->run.current_environment_id;
    ui_text(environment_name(env),956,251,23,env?COL_BAD:COL_TEAL);
    ui_wrap(environment_description(env),956,289,272,17,COL_DIM);
    snprintf(b,sizeof b,"产出适应倍率  × %.2f",rates.environment_multiplier);
    ui_text(b,956,367,18,COL_TEXT);
    snprintf(b,sizeof b,"%s %.0f 秒",env?"事件剩余":"下次事件",env?
             g->run.environment_time_left:g->run.event_interval_left);
    ui_text(b,956,401,17,COL_DIM);
    int owned=0;
    for(int i=0;i<MUTATION_COUNT;i++)if(sp->mutations[i])owned++;
    snprintf(b,sizeof b,"阶段 %d   已有突变 %d",species_phase(sp->species_id),owned);
    ui_text(b,956,450,18,COL_TEXT);
    ui_wrap("突变改变产出和适应特征；满足前置后可选择下一物种。",956,482,269,16,COL_DIM);
    snprintf(b,sizeof b,"采集 ATP  + %.2f  [空格]",economy_click_atp(g));
    ui_button((Rectangle){348,563,282,48},BTN_COLLECT,0,true,b);
    ui_button((Rectangle){646,563,128,48},BTN_MUTATION,0,true,"突变 [M]");
    int children[5];int count=species_children(sp->species_id,children,5);
    ui_button((Rectangle){790,563,128,48},BTN_SPECIATION,0,count>0,"分化 [V]");
    ui_button((Rectangle){28,563,142,48},BTN_SAVE,0,true,"保存 [F5]");
    ui_button((Rectangle){186,563,142,48},BTN_LOAD,0,true,"读档 [F9]");
    ui_button((Rectangle){938,563,149,48},BTN_PAUSE,0,true,g_ui.paused?"继续 [P]":"暂停 [P]");
    ui_button((Rectangle){1103,563,148,48},BTN_NEW,0,true,"重新开始");
    if(count==0)ui_text("已到达本阶段版本的演化终点，可继续培养或重新开始探索另一分支。",350,629,17,COL_TEAL);
    else ui_text("先积累 DNA 选择突变，再用生物量分化；升级可加快生产。",350,629,17,COL_DIM);
}

static void mutation_page(const GameState *g)
{
    char b[128];
    const MutationOfferState *o=&g->run.mutation_offer;
    ui_text("选择突变",62,111,30,COL_ACCENT);
    ui_text("候选会被保存。关闭再打开或读档，都不会免费换一批。",62,158,20,COL_DIM);
    for(int i=0;i<o->choice_count;i++) {
        int id=o->mutation_ids[i];const MutationDef *d=mutation_get(id);
        float x=62+i*590;
        ui_panel((Rectangle){x,211,565,308});
        ui_text(d->name,x+24,240,26,COL_DNA);
        ui_wrap(d->description,x+24,290,510,21,COL_TEXT);
        double atp_cost=evolution_mutation_atp_cost(g,id);
        snprintf(b,sizeof b,"DNA %.1f / %.1f    ATP %.1f / %.1f",
                 g->run.dna,o->dna_costs[i],g->run.atp,atp_cost);
        ui_text(b,x+24,396,18,COL_DIM);
        ui_button((Rectangle){x+24,447,517,48},BTN_CHOOSE,id,
                  g->run.dna>=o->dna_costs[i]&&g->run.atp>=atp_cost,"获得该突变");
    }
    if(o->choice_count==0)ui_text("当前可用突变已全部获得。",62,240,22,COL_TEXT);
    ui_button((Rectangle){1003,567,215,48},BTN_BACK,0,true,"返回培养皿 [Esc]");
}

static void speciation_page(const GameState *g)
{
    char b[256];int ids[5];
    int count=species_children(g->run.active_species[0].species_id,ids,5);
    ui_text("选择下一物种",62,111,30,COL_ACCENT);
    ui_text("分化需要前置突变和生物量。已有突变会保留到后代。",62,158,20,COL_DIM);
    for(int i=0;i<count&&i<2;i++) {
        int id=ids[i];float x=62+i*590;
        ui_panel((Rectangle){x,211,565,308});
        ui_text(species_name(id),x+24,240,26,COL_TEAL);
        ui_wrap(species_description(id),x+24,285,510,20,COL_TEXT);
        int req[4];int n=species_required_mutations(id,req,4);
        float y=348;
        for(int j=0;j<n;j++) {
            bool have=g->run.active_species[0].mutations[req[j]];
            snprintf(b,sizeof b,"%s  %s",have?"已满足":"还需要",mutation_get(req[j])->name);
            ui_text(b,x+24,y,18,have?COL_BIOMASS:COL_DIM);y+=28;
        }
        snprintf(b,sizeof b,"所需生物量 %.1f",evolution_speciation_cost(g,id));
        ui_text(b,x+24,413,18,COL_BIOMASS);
        ui_button((Rectangle){x+24,455,517,44},BTN_EVOLVE,id,
                  evolution_validate_speciation(g,0,id)==ACTION_OK,"分化为该物种");
    }
    if(!count)ui_text("已到达本阶段版本的演化终点。",62,240,22,COL_TEXT);
    ui_button((Rectangle){1003,567,215,48},BTN_BACK,0,true,"返回培养皿 [Esc]");
}

void screens_build(const GameState *g)
{
    g_ui.count=0;
    ClearBackground(COL_BG);
    ui_text("生命之树",28,25,32,COL_ACCENT);
    ui_text("TREE OF LIFE  /  第一阶段原型",227,37,19,COL_DIM);
    ui_text("EVOLUTION · SELECTION",953,37,18,COL_TEAL);
    if(g_ui.page==PAGE_MUTATION)mutation_page(g);
    else if(g_ui.page==PAGE_SPECIATION)speciation_page(g);
    else if(g_ui.page==PAGE_NEW_GAME||g_ui.page==PAGE_EXIT) {
        ui_panel((Rectangle){260,188,760,318});
        bool quitting=g_ui.page==PAGE_EXIT;
        ui_text(quitting?"保存并退出？":"重新开始？",296,226,30,COL_ACCENT);
        ui_wrap(quitting?"退出前会尝试保存。保存失败会留在游戏内，便于重试。":
                "这会重置当前内存进度。已有磁盘存档在下一次保存前仍会保留。",
                296,295,680,21,COL_TEXT);
        ui_button((Rectangle){296,406,320,54},quitting?BTN_CANCEL_EXIT:BTN_BACK,0,true,"取消，继续游戏");
        ui_button((Rectangle){640,406,344,54},quitting?BTN_CONFIRM_EXIT:BTN_CONFIRM_NEW,0,true,
                  quitting?"保存并退出":"确认重新开始");
    } else main_page(g);
    if(g_ui.message_left>0)ui_text(g_ui.message,28,650,18,g_ui.error?COL_BAD:COL_TEAL);
    else if(g_ui.paused)ui_text("已暂停；按 P 或“继续”恢复。",28,650,18,COL_ACCENT);
    DrawLine(28,682,1251,682,COL_LINE);
    ui_text(TEAM_DEPARTMENT,28,694,12,COL_DIM);
    ui_text(TEAM_MEMBER_A,213,694,12,COL_DIM);
    ui_text(TEAM_MEMBER_B,557,694,12,COL_DIM);
    ui_text(TEAM_MEMBER_C,901,694,12,COL_DIM);
}
