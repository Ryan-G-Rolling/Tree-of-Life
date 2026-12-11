/* Real production A+B tests: reduced content, both routes, file isolation and rollback. */
#include "game.h"
#include "evolution.h"
#include "environment.h"
#include "economy.h"
#include "save.h"
#include "balance.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static ActionResult act(GameState *g,ActionType t,int id)
{
    return game_apply_action(g,(GameAction){t,0,id,0});
}
static void init(GameState *g)
{
    game_init(g);g->run.rng_state=77;environment_init_run(g);
}
static void test_bounds_and_actions(void)
{
    GameState g;init(&g);
    assert(SPECIES_COUNT==5&&MUTATION_COUNT==8&&ENV_COUNT==2);
    assert(!species_get(5)&&!mutation_get(8));
    int ids[5];assert(species_children(0,ids,5)==2);
    for(int id=0;id<5;id++){
        int count=species_children(id,ids,5);
        for(int k=0;k<count;k++)assert(ids[k]>=0&&ids[k]<5);
    }
    GameState before=g;
    assert(act(&g,ACTION_BUY_RUN_UPGRADE,0).code==ACTION_NOT_ENOUGH_ATP);
    assert(memcmp(&before,&g,sizeof g)==0);
    for(int t=ACTION_OPEN_END_ERA;t<=ACTION_REFRESH_MUTATIONS;t++){
        assert(act(&g,(ActionType)t,0).code==ACTION_INVALID_TARGET);
        assert(memcmp(&before,&g,sizeof g)==0);
    }
    double expected=economy_click_atp(&g);
    assert(act(&g,ACTION_CLICK_ATP,0).code==ACTION_OK);
    assert(fabs(g.run.atp-expected)<1e-9);
    g.run.atp=100000;
    assert(act(&g,ACTION_BUY_RUN_UPGRADE,0).code==ACTION_OK);
    assert(g.run.run_upgrade_levels[0]==1);
    assert(g.run.knowledge==0&&g.run.active_species_count==1);
    puts("PASS: content bounds, failed purchase rollback, disabled action boundary, upgrades");
}
static void test_candidates_and_files(void)
{
    GameState g;init(&g);
    assert(act(&g,ACTION_GENERATE_MUTATION_OFFER,0).code==ACTION_OK);
    assert(g.run.mutation_offer.choice_count==2);
    GameState before=g;
    assert(act(&g,ACTION_GENERATE_MUTATION_OFFER,0).code==ACTION_OK);
    assert(memcmp(&before,&g,sizeof g)==0);
    int id=g.run.mutation_offer.mutation_ids[0];
    assert(act(&g,ACTION_CHOOSE_MUTATION,id).code==ACTION_NOT_ENOUGH_DNA);
    assert(memcmp(&before,&g,sizeof g)==0);
    assert(save_write("build/test-stage1.sav",&g)==SAVE_OK);
    GameState loaded;assert(save_read("build/test-stage1.sav",&loaded)==SAVE_OK);
    assert(memcmp(&g,&loaded,sizeof g)==0);
    g.run.dna=100000;g.run.atp=100000;
    assert(act(&g,ACTION_CHOOSE_MUTATION,id).code==ACTION_OK);
    assert(g.run.active_species[0].mutations[id]&&!g.run.mutation_offer.active);
    before=g;
    g.run.atp=NAN;assert(save_write("build/test-stage1.sav",&g)==SAVE_INVALID_DATA);
    assert(save_read("build/test-stage1.sav",&loaded)==SAVE_OK);
    assert(loaded.run.mutation_offer.active);
    FILE *f=fopen("build/test-stage1.sav","r+b");assert(f);
    fseek(f,8,SEEK_SET);unsigned int wrong=11;assert(fwrite(&wrong,4,1,f)==1);fclose(f);
    GameState protected=before;
    assert(save_read("build/test-stage1.sav",&before)==SAVE_BAD_VERSION);
    assert(memcmp(&before,&protected,sizeof before)==0);
    g=loaded;g.legacy.levels[0]=1;
    assert(save_write("build/test-stage1.sav",&g)==SAVE_INVALID_DATA);
    g=loaded;g.run.active_species[0].mutations[8]=true;
    assert(save_write("build/test-stage1.sav",&g)==SAVE_INVALID_DATA);
    assert(remove("build/test-stage1.sav")==0);
    puts("PASS: fixed offers, DNA rollback, save round trip, failed-write preservation, incompatible version/content");
}
static void test_fixed_step_and_environment(void)
{
    GameState a,b;init(&a);init(&b);
    game_update(&a,1.0);
    /* Reset the process-global transient remainder before testing the other sequence. */
    init(&b);for(int i=0;i<10;i++)game_update(&b,0.1);
    assert(memcmp(&a,&b,sizeof a)==0);
    GameState unchanged=b;
    game_update(&b,-1);game_update(&b,NAN);
    assert(memcmp(&unchanged,&b,sizeof b)==0);
    game_update(&b,FIRST_EVENT_DELAY+0.1);
    assert(b.run.current_environment_id==ENV_GLOBAL_WARMING);
    double weak=environment_multiplier_for_slot(&b,0);
    b.run.active_species[0].mutations[MUTATION_HEAT_RESISTANCE]=true;
    double adapted=environment_multiplier_for_slot(&b,0);
    assert(adapted>weak);
    game_update(&b,60);
    assert(b.run.current_environment_id>=0&&b.run.current_environment_id<2);
    puts("PASS: fixed-step partition, invalid dt, environment switching and trait response");
}
static void run_route(int target)
{
    GameState g;init(&g);
    bool completed=false;
    for(int second=0;second<1800;second++){
        /* A reproducible play policy uses the public action boundary, no resource injection. */
        for(int click=0;click<3;click++)act(&g,ACTION_CLICK_ATP,0);
        act(&g,ACTION_GENERATE_MUTATION_OFFER,0);
        MutationOfferState offer=g.run.mutation_offer;
        if(offer.active){
            int chosen=offer.mutation_ids[0];
            for(int i=1;i<offer.choice_count;i++)
                if(offer.dna_costs[i]<evolution_mutation_cost_for_slot(&g,0,chosen))chosen=offer.mutation_ids[i];
            act(&g,ACTION_CHOOSE_MUTATION,chosen);
        }
        if(g.run.active_species[0].species_id==0)act(&g,ACTION_SPECIATE,target);
        else {
            int next=target==SPECIES_CYANOBACTERIUM?SPECIES_ALGAL_EUKARYOTE:SPECIES_PROTOZOAN;
            if(act(&g,ACTION_SPECIATE,next).code==ACTION_OK){completed=true;break;}
        }
        if(g.run.run_upgrade_levels[0]<4)act(&g,ACTION_BUY_RUN_UPGRADE,0);
        if(g.run.run_upgrade_levels[1]<3)act(&g,ACTION_BUY_RUN_UPGRADE,1);
        if(g.run.run_upgrade_levels[2]<2)act(&g,ACTION_BUY_RUN_UPGRADE,2);
        game_update(&g,1.0);
        assert(g.run.active_species_count==1&&g.run.knowledge==0);
        assert(g.run.current_environment_id>=0&&g.run.current_environment_id<2);
    }
    assert(completed);
    assert(save_write("build/route.sav",&g)==SAVE_OK);
    GameState b;assert(save_read("build/route.sav",&b)==SAVE_OK);
    assert(memcmp(&g,&b,sizeof g)==0);assert(remove("build/route.sav")==0);
    printf("PASS: route %d reaches stage 2 at %.0fs via real actions; final save valid\n",target,g.run.elapsed_time);
}
int main(void)
{
    test_bounds_and_actions();test_candidates_and_files();
    test_fixed_step_and_environment();run_route(SPECIES_CYANOBACTERIUM);run_route(SPECIES_CHEMOLITHOTROPH);
    puts("STAGE1 ALL TESTS PASSED");return 0;
}
