#ifndef PROFILE_H
#define PROFILE_H
#include "save.h"
#include <stdint.h>
#define PROFILE_PATH_MAX 1800
#define CAREER_MAX 512
typedef struct { int id, progress, target, unlocked; } CareerEntry;
typedef struct {
    bool species[MAX_SPECIES], mutations[MAX_MUTATIONS];
    CareerEntry entries[CAREER_MAX]; int count;
} Career;
typedef struct { int master, music, sfx, muted, fullscreen, quality, width, height; } UserSettings;
typedef struct {
    char name[97]; double played; int64_t saved;
    SaveResult status; bool exists, backup; int era, species;
} SaveSlot;
typedef struct {
    char root[PROFILE_PATH_MAX]; SaveSlot slots[3]; Career career; UserSettings settings;
    int recent; unsigned int imported[8]; int imported_count;
    bool career_dirty, metadata_dirty, career_blocked, metadata_blocked, settings_blocked;
    char notice[256];
} UserProfile;
void profile_settings_default(UserSettings *s);
bool profile_init(UserProfile *p, const char *isolated_root);
void profile_scan(UserProfile *p);
void profile_path(const UserProfile *p,int slot,char *out,size_t n);
bool profile_flush(UserProfile *p);
bool profile_save_settings(UserProfile *p);
bool profile_save(UserProfile *p,int slot,const GameState *game);
bool profile_load(UserProfile *p,int slot,GameState *game);
bool profile_delete(UserProfile *p,int slot);
bool profile_restore(UserProfile *p,int slot);
void profile_import(UserProfile *p,const char *application_dir);
CareerEntry *career_entry(Career *c,int id,bool create);
/* Implemented beside the existing achievement queries; no rule state is mutated. */
void career_bind(Career *c);
bool career_observe(Career *c,const GameState *game);
bool career_species_known(const GameState *g,int id);
bool career_mutation_known(const GameState *g,int id);
#endif
