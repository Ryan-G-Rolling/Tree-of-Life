#include "profile.h"
#include "user_io.h"
#include "game.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <limits.h>

typedef struct { char names[3][97]; double played[3]; int recent, count; unsigned int imports[8]; } DiskMeta;
typedef struct { unsigned char species[MAX_SPECIES], mutations[MAX_MUTATIONS]; int count; CareerEntry entries[CAREER_MAX]; } DiskCareer;
static unsigned int hash_bytes(const void *data,size_t n) {
    const unsigned char *b=data; unsigned int h=2166136261u;
    for(size_t i=0;i<n;i++)h=(h^b[i])*16777619u;
    return h;
}
static void path(const UserProfile *p,const char *leaf,char *out,size_t n) { snprintf(out,n,"%s/%s",p->root,leaf); }
void profile_path(const UserProfile *p,int slot,char *out,size_t n) { snprintf(out,n,"%s/saves/slot-%d.sav",p->root,slot+1); }
static bool read_blob(const char *f,void *data,size_t n) {
    FILE *in=user_open(f,"rb"); if(!in)return false;
    unsigned int header[4];
    bool ok=fread(header,sizeof header,1,in)==1 && header[0]==0x544f4c50 && header[1]==1 && header[2]==n;
    if(ok)ok=fread(data,n,1,in)==1 && fgetc(in)==EOF && !ferror(in) && hash_bytes(data,n)==header[3];
    fclose(in); return ok;
}
static bool load_blob(UserProfile *p,const char *leaf,void *data,size_t n,bool *blocked) {
    char f[2048],bak[2056]; path(p,leaf,f,sizeof f); snprintf(bak,sizeof bak,"%s.bak",f);
    if(read_blob(f,data,n))return true;
    if(read_blob(bak,data,n)) { snprintf(p->notice,sizeof p->notice,"记录异常，已读取有效备份；原文件保留"); return true; }
    *blocked=user_exists(f)||user_exists(bak);
    if(*blocked)snprintf(p->notice,sizeof p->notice,"记录损坏：原文件已保留，本次不覆盖，请检查数据目录");
    return false;
}
static bool write_blob(const UserProfile *p,const char *leaf,const void *data,size_t n) {
    char f[2048],tmp[2056],bak[2056]; path(p,leaf,f,sizeof f);
    snprintf(tmp,sizeof tmp,"%s.tmp",f); snprintf(bak,sizeof bak,"%s.bak",f);
    void *old=malloc(n); if(!old)return false;
    bool valid=read_blob(f,old,n); free(old);
    if(valid && !user_copy_atomic(f,bak))return false;
    FILE *out=user_open(tmp,"wb"); if(!out)return false;
    unsigned int header[4]={0x544f4c50,1,(unsigned int)n,hash_bytes(data,n)};
    bool ok=fwrite(header,sizeof header,1,out)==1 && fwrite(data,n,1,out)==1 && fflush(out)==0;
    if(fclose(out)!=0)ok=false;
    if(ok) { void *check=malloc(n); ok=check && read_blob(tmp,check,n); free(check); }
    if(ok)ok=user_replace(tmp,f)!=0;
    if(!ok)user_remove(tmp);
    return ok;
}
void profile_settings_default(UserSettings *s) { *s=(UserSettings){100,100,100,0,0,0,1600,900}; }
static void validate_settings(UserSettings *s) {
    UserSettings d; profile_settings_default(&d);
    if(s->master<0||s->master>100)s->master=d.master;
    if(s->music<0||s->music>100)s->music=d.music;
    if(s->sfx<0||s->sfx>100)s->sfx=d.sfx;
    if(s->muted<0||s->muted>1)s->muted=0;
    if(s->fullscreen<0||s->fullscreen>1)s->fullscreen=0;
    if(s->quality<0||s->quality>3)s->quality=0;
    if(s->width<320||s->width>16384)s->width=d.width;
    if(s->height<240||s->height>16384)s->height=d.height;
}
bool profile_init(UserProfile *p,const char *root) {
    memset(p,0,sizeof *p); p->recent=-1; profile_settings_default(&p->settings);
    if(root)snprintf(p->root,sizeof p->root,"%s",root);
    else {
#ifdef _WIN32
        wchar_t w[2048]; char utf[1600];
        DWORD n=GetEnvironmentVariableW(L"LOCALAPPDATA",w,2048);
        if(!n||n>=2048||!WideCharToMultiByte(CP_UTF8,0,w,-1,utf,sizeof utf,NULL,NULL))return false;
        snprintf(p->root,sizeof p->root,"%s/TreeOfLife",utf);
#else
        const char *home=getenv("HOME"); if(!home)return false;
        snprintf(p->root,sizeof p->root,"%s/.treeoflife",home);
#endif
    }
    char dir[2048]; path(p,"saves",dir,sizeof dir);
    bool ok=user_mkdir(p->root)&&user_mkdir(dir);
    for(int i=0;i<3;i++)snprintf(p->slots[i].name,sizeof p->slots[i].name,"生命旅程 %d",i+1);
    DiskMeta m={0};
    if(load_blob(p,"slots.dat",&m,sizeof m,&p->metadata_blocked)) {
        bool valid=m.recent>=-1&&m.recent<3&&m.count>=0&&m.count<=8;
        for(int i=0;i<3;i++)if(!memchr(m.names[i],0,97)||m.played[i]<0||m.played[i]>1e12||m.played[i]!=m.played[i])valid=false;
        if(valid) { p->recent=m.recent;p->imported_count=m.count;memcpy(p->imported,m.imports,sizeof m.imports);
            for(int i=0;i<3;i++){memcpy(p->slots[i].name,m.names[i],97);p->slots[i].played=m.played[i];} }
        else p->metadata_blocked=true;
    }
    DiskCareer c={0};
    if(load_blob(p,"career.dat",&c,sizeof c,&p->career_blocked)) {
        bool valid=c.count>=0&&c.count<=CAREER_MAX;
        for(int i=0;i<MAX_SPECIES;i++)if(c.species[i]>1)valid=false;
        for(int i=0;i<MAX_MUTATIONS;i++)if(c.mutations[i]>1)valid=false;
        if(valid)for(int i=0;i<c.count;i++) {
            CareerEntry e=c.entries[i]; if(e.id<0||e.progress<0||e.target<1||e.progress>e.target||e.target>1000000||e.unlocked<0||e.unlocked>1)valid=false;
            for(int j=0;j<i;j++)if(e.id==c.entries[j].id)valid=false;
        }
        if(valid){for(int i=0;i<MAX_SPECIES;i++)p->career.species[i]=c.species[i]!=0;
            for(int i=0;i<MAX_MUTATIONS;i++)p->career.mutations[i]=c.mutations[i]!=0;
            p->career.count=c.count;memcpy(p->career.entries,c.entries,sizeof c.entries);}
        else p->career_blocked=true;
    }
    UserSettings s;
    if(load_blob(p,"settings.dat",&s,sizeof s,&p->settings_blocked)){validate_settings(&s);p->settings=s;}
    profile_scan(p);
    if(!ok)snprintf(p->notice,sizeof p->notice,"无法创建数据目录，进度无法保存");
    return ok;
}
void profile_scan(UserProfile *p) {
    for(int i=0;i<3;i++) {
        char f[2048],bak[2056]; GameState g; profile_path(p,i,f,sizeof f);snprintf(bak,sizeof bak,"%s.bak",f);
        SaveSlot *s=&p->slots[i];s->exists=user_exists(f);s->status=save_probe(f,&g);s->saved=user_mtime(f);
        if(s->status==SAVE_OK){s->era=g.run.era;s->species=g.run.active_species[0].species_id;}
        s->backup=save_probe(bak,&g)==SAVE_OK;
    }
}
bool profile_flush(UserProfile *p) {
    bool ok=true;
    if(p->career_dirty) {
        DiskCareer c={0}; for(int i=0;i<MAX_SPECIES;i++)c.species[i]=p->career.species[i];
        for(int i=0;i<MAX_MUTATIONS;i++)c.mutations[i]=p->career.mutations[i];
        c.count=p->career.count;memcpy(c.entries,p->career.entries,sizeof c.entries);
        if(p->career_blocked||!write_blob(p,"career.dat",&c,sizeof c))ok=false;else p->career_dirty=false;
    }
    if(p->metadata_dirty) {
        DiskMeta m={0};m.recent=p->recent;m.count=p->imported_count;memcpy(m.imports,p->imported,sizeof m.imports);
        for(int i=0;i<3;i++){memcpy(m.names[i],p->slots[i].name,97);m.played[i]=p->slots[i].played;}
        if(p->metadata_blocked||!write_blob(p,"slots.dat",&m,sizeof m))ok=false;else p->metadata_dirty=false;
    }
    return ok;
}
bool profile_save_settings(UserProfile *p) { return !p->settings_blocked&&write_blob(p,"settings.dat",&p->settings,sizeof p->settings); }
bool profile_save(UserProfile *p,int slot,const GameState *g) {
    if(slot<0||slot>=3)return false;
    char f[2048],bak[2056];GameState old;profile_path(p,slot,f,sizeof f);snprintf(bak,sizeof bak,"%s.bak",f);
    if(save_probe(f,&old)==SAVE_OK && !user_copy_atomic(f,bak))return false;
    if(save_write(f,g)!=SAVE_OK)return false;
    p->recent=slot;p->metadata_dirty=true;profile_scan(p);
    return profile_flush(p);
}
bool profile_load(UserProfile *p,int slot,GameState *g) {
    if(slot<0||slot>=3)return false;
    char f[2048]; profile_path(p,slot,f,sizeof f);
    if(save_read(f,g)!=SAVE_OK)return false;
    p->recent=slot;p->metadata_dirty=true;return true;
}
bool profile_delete(UserProfile *p,int slot) {
    if(slot<0||slot>=3)return false;
    char f[2048],bak[2056];profile_path(p,slot,f,sizeof f);snprintf(bak,sizeof bak,"%s.bak",f);
    if(user_exists(f)&&user_remove(f)!=0)return false;
    if(user_exists(bak)&&user_remove(bak)!=0)return false;
    p->slots[slot].played=0;snprintf(p->slots[slot].name,97,"生命旅程 %d",slot+1);
    if(p->recent==slot)p->recent=-1;
    p->metadata_dirty=true;profile_scan(p);return profile_flush(p);
}
bool profile_restore(UserProfile *p,int slot) {
    if(slot<0||slot>=3)return false;
    char f[2048],bak[2056],tmp[2056],bad[2056];GameState g;profile_path(p,slot,f,sizeof f);
    snprintf(bak,sizeof bak,"%s.bak",f);snprintf(tmp,sizeof tmp,"%s.restore",f);snprintf(bad,sizeof bad,"%s.damaged",f);
    if(save_probe(bak,&g)!=SAVE_OK||!user_copy(bak,tmp)||save_probe(tmp,&g)!=SAVE_OK)return false;
    if(user_exists(f)&&!user_copy(f,bad))return false;
    if(!user_replace(tmp,f))return false;
    profile_scan(p);return true;
}
CareerEntry *career_entry(Career *c,int id,bool create) {
    for(int i=0;i<c->count;i++)if(c->entries[i].id==id)return &c->entries[i];
    if(!create||c->count>=CAREER_MAX)return NULL;
    CareerEntry *e=&c->entries[c->count++];*e=(CareerEntry){id,0,1,0};return e;
}
void profile_import(UserProfile *p,const char *app) {
    char paths[2][2048];snprintf(paths[0],sizeof paths[0],"%s/saves/treeoflife-v8.sav",app);
    size_t n=strlen(app);while(n>0&&(app[n-1]=='/'||app[n-1]=='\\'))n--;
    if(n>=12 && !strncmp(app+n-12,"deliverables",12))snprintf(paths[1],sizeof paths[1],"%.*s/saves/treeoflife-v8.sav",(int)(n-12),app);
    else snprintf(paths[1],sizeof paths[1],"%s/deliverables/saves/treeoflife-v8.sav",app);
    if(user_mtime(paths[1])>user_mtime(paths[0])){char t[2048];memcpy(t,paths[0],2048);memcpy(paths[0],paths[1],2048);memcpy(paths[1],t,2048);}
    for(int k=0;k<2;k++) {
        GameState g;if(!user_exists(paths[k]))continue;
        SaveResult r=save_probe(paths[k],&g);
        if(r!=SAVE_OK){snprintf(p->notice,sizeof p->notice,"旧存档不兼容或损坏，已保留原件，未自动覆盖");continue;}
        unsigned int h=hash_bytes(&g,sizeof g);bool seen=false;
        for(int j=0;j<p->imported_count;j++)if(p->imported[j]==h)seen=true;
        if(seen)continue;
        p->career_dirty|=career_observe(&p->career,&g);
        int slot=-1;for(int j=0;j<3;j++)if(!p->slots[j].exists&&!p->slots[j].backup){slot=j;break;}
        if(slot<0){snprintf(p->notice,sizeof p->notice,"旧存档尚未导入：三个槽位已满，原件保留");continue;}
        if(p->imported_count>=8)continue;
        if(profile_save(p,slot,&g)){p->imported[p->imported_count++]=h;p->metadata_dirty=true;profile_flush(p);}
    }
}
