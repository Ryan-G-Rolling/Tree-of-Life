#include "app.h"
#include "profile.h"
/*
 * ui.c  ——  UI 状态机、超采样画布、点击粒子与提示条（Member C）
 *
 * 全文件唯一允许写游戏数据的地方：把玩家意图打包成 GameAction 交给 A。
 * 这里没有一处 game->run.xxx = ...，也没有一处资源公式。
 *
 * 画布：逻辑 1280×720（16:9），画布 = UI_W*SS × UI_H*SS，SS 为整数。
 *   SS=1 → 1280×720，SS=2 → 2560×1440，SS=3 → 3840×2160（真 4K UHD，截图用）。
 *
 * 爽感系统（本轮新增）：
 *   · punch      —— 点击时主体膨胀 5%，0.35s 内回弹（Cookie Clicker 的“捏一下”）
 *   · ui_fx_*    —— 点击炸出的 18 粒荧光星火，加法混合、带拖尾与重力
 *   · gain_t     —— 皿上浮出的 "+N ATP"，上升 40px 后淡出
 *   三者都不写游戏状态，只活在 g_ui 里。
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "raylib.h"
#include "ui.h"
#include "ui_internal.h"
#include "ui_adapter.h"
#include "embedded.h"
#include "atmosphere.h"
#include "codex.h"
#include "habitat.h"

UIState g_ui;

static RenderTexture2D g_canvas;

/* ---------------- 交互音效 ----------------
 * 早先只有 click / buy / evolve 三个，于是"关弹层""切页签""点不动"
 * 一律播 buy 的钱币声 —— 玩家听到的信息和实际发生的事对不上。
 * 这一版按"发生了什么"拆开：打开是上行、关闭是下行、拒绝是两声闷哼。
 * 索引顺序与 k_sfx[] 一一对应，与 EmbId 的顺序无关（表里显式写了资源 id），
 * 所以中间插一个新音效不会把后面的全错位。 */
enum {
    SFX_CLICK = 0, SFX_BUY, SFX_EVOLVE,
    SFX_HOVER, SFX_TAB, SFX_OPEN, SFX_CLOSE, SFX_DENY,
    SFX_ACHIEVE, SFX_CRISIS, SFX_ERA, SFX_REWARD, SFX_SPECIATE, SFX_MUTATE,
    SFX_COUNT
};

/* vol  = 该音效的基准音量，合成时已经归一化过峰值，这里只做相对微调；
 * gap  = 同一音效的最短重放间隔（秒）。hover 必须节流，否则鼠标划过
 *        一排按钮就是"滴滴滴滴"；其余只防同帧重复触发。 */
static const struct {
    const char *name;     /* 只用于日志与测试断言，运行时按索引取 */
    EmbId id;
    const char *path;
    float vol;
    float gap;
} k_sfx[SFX_COUNT] = {
    { "click",    EMB_CLICK,    "assets/sfx/click.wav",    1.00f, 0.020f },
    { "buy",      EMB_BUY,      "assets/sfx/buy.wav",      1.00f, 0.030f },
    { "evolve",   EMB_EVOLVE,   "assets/sfx/evolve.wav",   1.00f, 0.050f },
    { "hover",    EMB_HOVER,    "assets/sfx/hover.wav",    0.70f, 0.070f },
    { "tab",      EMB_TAB,      "assets/sfx/tab.wav",      0.90f, 0.030f },
    { "open",     EMB_OPEN,     "assets/sfx/open.wav",     0.90f, 0.040f },
    { "close",    EMB_CLOSE,    "assets/sfx/close.wav",    0.90f, 0.040f },
    { "deny",     EMB_DENY,     "assets/sfx/deny.wav",     0.95f, 0.120f },
    { "achieve",  EMB_ACHIEVE,  "assets/sfx/achieve.wav",  1.00f, 0.300f },
    { "crisis",   EMB_CRISIS,   "assets/sfx/crisis.wav",   1.00f, 0.300f },
    { "era",      EMB_ERA,      "assets/sfx/era.wav",      1.00f, 1.500f },  /* 2.2s 长音，间隔要跟上 */
    { "reward",   EMB_REWARD,   "assets/sfx/reward.wav",   0.95f, 0.060f },
    { "speciate", EMB_SPECIATE, "assets/sfx/speciate.wav", 1.00f, 0.600f },
    { "mutate",   EMB_MUTATE,   "assets/sfx/mutate.wav",   0.95f, 0.060f },
};

static Sound g_sfx[SFX_COUNT];
static float g_sfx_last[SFX_COUNT];   /* 上次播放的时刻（g_ui.time），用于节流 */
static bool g_audio = false;
static bool g_muted = false;          /* 截图模式由 main 置位，见 ui_set_muted */
static bool g_user_mute = false;      /* 玩家按 M 切换；与截图强制静音分开，
                                       * 否则 --shot 跑完会把玩家自己的设置改掉 */
static int  g_hot_prev = -1;          /* 上一帧的悬停按钮，用于 hover 音只响"进入"那一刻 */

/* ---------------- 背景音乐 ----------------
 * 和音效不是一类：音效是 Sound（一次性，播完释放），BGM 是 Music 流
 * （循环，按缓冲区取）。所以加载、播放、音量、释放都走另一套接口。
 *
 * 音量分三层相乘，缺失任何一层都会让"危机"这个设计失效：
 *   g_bgm_vol   基准（0.34）—— 音乐是背景，不能盖住音效和思考
 *   g_bgm_duck  危机压低（→0.32）—— 危机时该听见的是警报，不是和弦
 *   g_bgm_pitch 危机降调（→0.955）—— 连带变慢，像磁带被拉住
 * 后两者都做指数平滑，避免 0.1 秒内音量骤降造成的"抽一下"。 */
static Music g_bgm = { 0 };
static bool  g_bgm_ok = false;
static float g_bgm_vol = 0.34f;
static float user_master=1.0f,user_music=1.0f,user_sfx=1.0f;
void ui_apply_audio(int master,int music,int sfx,bool muted) {
    user_master=master/100.0f;user_music=music/100.0f;user_sfx=sfx/100.0f;g_user_mute=muted;
    for(int i=0;i<SFX_COUNT;i++)if(IsSoundValid(g_sfx[i]))SetSoundVolume(g_sfx[i],muted?0:k_sfx[i].vol*user_master*user_sfx);
}
static float g_bgm_duck = 1.0f;
static float g_bgm_pitch = 1.0f;

void ui_set_muted(bool muted) { g_muted = muted; }

static bool audio_silent(void) { return g_muted || g_user_mute; }

/* 音效加载：内嵌优先（单文件版），否则退回文件路径。
 * 波形先解到内存再转 Sound，解完立刻 UnloadWave —— 与 LoadSound 内部一致。
 * 缺任何一个都不算错：静音不影响玩法（原代码也是用 FileExists 挡一层）。 */
static Sound load_sound(EmbId id, const char *path)
{
    const unsigned char *data = NULL;
    int size = 0;
    Wave w = { 0 };
    if (emb_get(id, &data, &size)) {
        w = LoadWaveFromMemory(".wav", data, size);
    } else if (FileExists(path)) {
        w = LoadWave(path);
    }
    if (!IsWaveValid(w)) return (Sound){ 0 };
    Sound snd = LoadSoundFromWave(w);
    UnloadWave(w);
    return snd;
}

/* BGM 加载：Music 是流，不能像 Sound 那样"解成 Wave 再丢"。
 * 内存版必须由 raylib 持有 PCM（它自己按缓冲区取），所以这里**不能**
 * UnloadWave —— 交给 UnloadMusicStream 收尾。 */
static Music load_music(EmbId id, const char *path)
{
    const unsigned char *data = NULL;
    int size = 0;
    if (emb_get(id, &data, &size)) {
        return LoadMusicStreamFromMemory(".wav", data, size);
    }
    if (FileExists(path)) return LoadMusicStream(path);
    return (Music){ 0 };
}

/* 危机期间的听觉环境：不只是音效响一下，整条音乐都被压住、拖慢。
 * 判定用的是"事件正在生效"而不是"横幅还在 2.2 秒内" —— 真正的危机常常
 * 持续几十秒，如果只压 2.2 秒，剩下的时间玩家又会听到轻快的和弦。 */
static bool bgm_in_crisis(const GameState *game)
{
    if (!game || game->phase != PHASE_RUNNING) return false;
    double rem = 0.0, tot = 1.0;
    bool in_event = false;
    ua_environment_timer(game, &rem, &tot, &in_event);
    return in_event && ua_environment_is_crisis(game->run.current_environment_id);
}

/* 每帧调用（在 ui_render 开头）。三件事：喂流、平滑音量、平滑音高。
 * dt 已经在别处 clamp 到 0.12，所以指数逼近不会因为掉帧跳过头。 */
static void bgm_update(const GameState *game, float dt)
{
    if (!g_bgm_ok) return;

    UpdateMusicStream(g_bgm);

    bool crisis = bgm_in_crisis(game) && !audio_silent();
    float k = 1.0f - expf(-dt * 3.2f);        /* 时间常数 ~0.31s */

    g_bgm_duck  += ((crisis ? 0.32f : 1.0f) - g_bgm_duck) * k;
    g_bgm_pitch += ((crisis ? 0.955f : 1.0f) - g_bgm_pitch) * k;

    SetMusicVolume(g_bgm, audio_silent() ? 0.0f : g_bgm_vol * g_bgm_duck * user_master * user_music);
    SetMusicPitch(g_bgm, g_bgm_pitch);
}

/* ================= 超采样画布 ================= */

static int g_ss = 0;        /* 当前画布实际 SS；0 表示还没创建 */
static int g_ss_forced = 0; /* 0 = 自动，UI_SS_MIN..UI_SS_MAX = 强制（命令行指定） */

void ui_set_forced_ss(int ss)
{
    if (ss < 0) ss = 0;
    if (ss > UI_SS_MAX) ss = UI_SS_MAX;
    g_ss_forced = ss;
}

int ui_canvas_ss(void) { return (g_ss >= UI_SS_MIN && g_ss <= UI_SS_MAX) ? g_ss : UI_SS_MIN; }

/* SS = clamp(ceil(min(winW/UI_W, winH/UI_H)), UI_SS_MIN, UI_SS_MAX)
 * 减一个极小量再取整：避免 2560×1440 这类恰好整数倍的档位被浮点误差抬高一档。 */
static int compute_ss(void)
{
    if (g_ss_forced >= UI_SS_MIN && g_ss_forced <= UI_SS_MAX) return g_ss_forced;

    float sw = (float)GetScreenWidth();
    float sh = (float)GetScreenHeight();
    if (sw < 1.0f || sh < 1.0f) return UI_SS_MIN;

    float fx = sw / (float)UI_W;
    float fy = sh / (float)UI_H;
    float f = (fx < fy) ? fx : fy;

    int ss = (int)ceilf(f - 0.0001f);
    if (ss < UI_SS_MIN) ss = UI_SS_MIN;
    if (ss > UI_SS_MAX) ss = UI_SS_MAX;
    return ss;
}

static void canvas_ensure(int ss)
{
    if (ss < UI_SS_MIN) ss = UI_SS_MIN;
    if (ss > UI_SS_MAX) ss = UI_SS_MAX;
    if (ss == g_ss && IsRenderTextureValid(g_canvas)) return;

    if (IsRenderTextureValid(g_canvas)) UnloadRenderTexture(g_canvas);

    g_canvas = LoadRenderTexture(UI_W * ss, UI_H * ss);
    /* 老旧显卡建不出 3840×2160 的 FBO：宁可退回 SS=1 也不能黑屏。 */
    if (!IsRenderTextureValid(g_canvas) && ss > UI_SS_MIN) {
        TraceLog(LOG_WARNING, "UI canvas: SS=%d (%dx%d) failed, falling back to SS=%d",
                 ss, UI_W * ss, UI_H * ss, UI_SS_MIN);
        ss = UI_SS_MIN;
        g_canvas = LoadRenderTexture(UI_W * ss, UI_H * ss);
    }
    SetTextureFilter(g_canvas.texture, TEXTURE_FILTER_BILINEAR);
    g_ss = ss;

    /* 氛围层按新 SS 重烧（内部只做一次 int 比较） */
    atm_ensure();

    TraceLog(LOG_INFO, "UI canvas: %dx%d (SS=%d) for window %dx%d",
             UI_W * ss, UI_H * ss, ss, GetScreenWidth(), GetScreenHeight());
}

static Camera2D ui_camera(void)
{
    Camera2D cam = { 0 };
    cam.offset = (Vector2){ 0.0f, 0.0f };
    cam.target = (Vector2){ 0.0f, 0.0f };
    cam.rotation = 0.0f;
    cam.zoom = (float)ui_canvas_ss();
    return cam;
}

/* ================= 辅助 ================= */

static UiScreen screen_from_phase(GamePhase phase)
{
    switch (phase) {
    case PHASE_END_ERA_PREVIEW: return UI_SCREEN_END_ERA;
    case PHASE_LEGACY:          return UI_SCREEN_LEGACY;
    default:                    return UI_SCREEN_MAIN;
    }
}

static void toast(const char *text, bool bad, float seconds)
{
    snprintf(g_ui.toast, sizeof(g_ui.toast), "%s", text ? text : "");
    g_ui.toast_t = seconds;
    g_ui.toast_bad = bad;
}

/* 播放一个交互音效。scale 用来临时压低（例如"条件不足"的拒绝声不比正常点击响）。
 *
 * 节流：同一个音效在 gap 秒内不重放。这解决两个实际问题 ——
 *   ① 鼠标横扫一排按钮，hover 会连成一条"滴滴滴"；
 *   ② 一帧里同时触发两件事（例如分化成功同时解锁成就），两个音叠在一起会削波。
 * 用 g_ui.time 而不是累计浮点，偏移由渲染帧推进，不受帧率影响。 */
static void play_sfx(int id, float scale)
{
    if (!g_audio || audio_silent()) return;
    if (id < 0 || id >= SFX_COUNT) return;
    if (g_sfx_last[id] > 0.0f && g_ui.time - g_sfx_last[id] < k_sfx[id].gap) return;
    if (!IsSoundValid(g_sfx[id])) return;
    g_sfx_last[id] = g_ui.time;

    float v = k_sfx[id].vol * scale * user_master * user_sfx;
    if (v > 1.0f) v = 1.0f;
    if (v <= 0.0f) return;
    SetSoundVolume(g_sfx[id], v);
    PlaySound(g_sfx[id]);
}

/* 按钮 → 音效。分类依据是"这个按钮让玩家感到发生了什么"，
 * 不是按钮在哪个页面：所以树状/环状切换和页签共用 tab，而"确认转生"
 * 和"进化"共用 evolve —— 它们都是不可逆的里程碑。 */
static int sfx_for_button(UiButtonId id)
{
    switch (id) {
    case UI_BTN_CLICK:            return SFX_CLICK;

    /* 花钱 */
    case UI_BTN_UPGRADE:
    case UI_BTN_BUY_CAPACITY:
    case UI_BTN_BUY_RESERVE:
    case UI_BTN_BUY_LEGACY:
    case UI_BTN_BUY_INSIGHT:      return SFX_BUY;

    /* 得到一个东西 */
    case UI_BTN_CHOOSE_MUTATION:  return SFX_MUTATE;
    case UI_BTN_SPECIATE:         return SFX_SPECIATE;
    case UI_BTN_COLLECT_BUFF:     return SFX_REWARD;

    /* 打开 / 关闭成对：上行 vs 下行，方向本身就是语义 */
    case UI_BTN_OPEN_SPECIATION:
    case UI_BTN_OPEN_CODEX:
    case UI_BTN_OPEN_TREE:
    case UI_BTN_OPEN_ACHIEVEMENT:
    case UI_BTN_OPEN_MUT_LIST:
    case UI_BTN_OPEN_MUTATION:
    case UI_BTN_OPEN_END_ERA:
    case UI_BTN_CODEX_ENTRY:      return SFX_OPEN;

    case UI_BTN_CLOSE_OVERLAY:
    case UI_BTN_BACKDROP:
    case UI_BTN_CODEX_BACK:
    case UI_BTN_CANCEL_END_ERA:   return SFX_CLOSE;

    /* 不可逆的里程碑 */
    /* 确认结算曾经接的是 evolve —— 但 ui_notify_result 在 ACTION_CONFIRM_END_ERA
     * 成功时也会播 era，于是"按键的琶音"和"新阶段的钟"叠在同一帧，听起来是
     * 一坨。这里统一成 era：按钮先响，结果处理那一发被 1.5s 重放间隔吃掉，
     * 净效果是"正好响一次"，而且时刻落在按下那一刻。 */
    case UI_BTN_CONFIRM_END_ERA:  return SFX_ERA;
    case UI_BTN_START_NEW_RUN:    return SFX_EVOLVE;

    /* 页签、翻页、视图切换、复位、保留亲本 —— 都是"换个看法"，用最轻的纸声 */
    default:                      return SFX_TAB;
    }
}

/* 测试用：返回"这个按钮会播哪个音效"的名字。
 * 把"映射看起来是对的"变成可回归的断言 —— 音效最典型的退化不是崩塌，
 * 而是某次重构把「关闭」接回了 buy，玩家听到的是钱币声而不是退出感，
 * 却没人会为此提 issue。test-layout 的 test_sfx_routing 读这个函数。 */
const char *ui_debug_sfx_name_for_button(int button_id)
{
    int id = sfx_for_button((UiButtonId)button_id);
    return (id >= 0 && id < SFX_COUNT) ? k_sfx[id].name : "?";
}

static bool action_needs_game(UiButtonId id)
{
    switch (id) {
    case UI_BTN_CLICK:
    case UI_BTN_UPGRADE:
    case UI_BTN_OPEN_MUTATION:
    case UI_BTN_CHOOSE_MUTATION:
    case UI_BTN_REFRESH_MUTATION:
    case UI_BTN_SPECIATE:
    case UI_BTN_OPEN_END_ERA:
    case UI_BTN_CANCEL_END_ERA:
    case UI_BTN_CONFIRM_END_ERA:
    case UI_BTN_BUY_LEGACY:
    case UI_BTN_START_NEW_RUN:
    case UI_BTN_COLLECT_BUFF:
    case UI_BTN_BUY_INSIGHT:
    case UI_BTN_BUY_CAPACITY:
    case UI_BTN_BUY_RESERVE:
        return true;
    default:
        return false;
    }
}

static void fill_action(const UiButton *b, GameAction *out)
{
    memset(out, 0, sizeof(*out));
    switch (b->id) {
    case UI_BTN_COLLECT_BUFF:     out->type = ACTION_COLLECT_BUFF; break;
    case UI_BTN_BUY_INSIGHT:      out->type = ACTION_BUY_INSIGHT; break;
    case UI_BTN_BUY_CAPACITY:     out->type = ACTION_BUY_CAPACITY; break;
    case UI_BTN_BUY_RESERVE:      out->type = ACTION_BUY_RESERVE; break;
    case UI_BTN_CLICK:            out->type = ACTION_CLICK_ATP; break;
    case UI_BTN_UPGRADE:          out->type = ACTION_BUY_RUN_UPGRADE; out->target_id = b->target_id; break;
    case UI_BTN_OPEN_MUTATION:    out->type = ACTION_GENERATE_MUTATION_OFFER; out->target_species_slot = b->target_id; break;
    case UI_BTN_CHOOSE_MUTATION:  out->type = ACTION_CHOOSE_MUTATION; out->target_id = b->target_id; out->option = b->option; break;
    case UI_BTN_REFRESH_MUTATION: out->type = ACTION_REFRESH_MUTATIONS; out->target_species_slot = b->target_id; break;
    case UI_BTN_SPECIATE:         out->type = ACTION_SPECIATE; out->target_species_slot = 0; out->target_id = b->target_id; out->option = b->option; break;
    case UI_BTN_OPEN_END_ERA:     out->type = ACTION_OPEN_END_ERA; break;
    case UI_BTN_CANCEL_END_ERA:   out->type = ACTION_CANCEL_END_ERA; break;
    case UI_BTN_CONFIRM_END_ERA:  out->type = ACTION_CONFIRM_END_ERA; break;
    case UI_BTN_BUY_LEGACY:       out->type = ACTION_BUY_LEGACY; out->target_id = b->target_id; break;
    case UI_BTN_START_NEW_RUN:    out->type = ACTION_START_NEW_RUN; break;
    default: return;
    }
}

/* 纯 UI 行为：只改 g_ui，不碰 GameState */
void ui_handle_local_button(const UiButton *b, const GameState *game)
{
    if (!b || !game || !b->enabled) return;
    switch (b->id) {
    case UI_BTN_OPEN_SPECIATION: {
        if (!b->enabled) {
            toast("还没有可用的分化方向：先通过突变满足前置条件", true, 3.0f);
            break;
        }
        g_ui.overlay = UI_OVL_SPECIATION;
        g_ui.speciation_page = 0;
        int children[SPECIES_COUNT];
        int n = ua_speciation_children(game, children, SPECIES_COUNT);
        for (int i = 0; i < n; ++i)
            if (children[i] == b->target_id) g_ui.speciation_page = i / UI_SPECIATION_PAGE_SIZE;
        g_ui.ovl_t = 0.0f;
        g_ui.keep_parent = (game->legacy.levels[LEGACY_DIVERSIFICATION] >= 2) ? 1 : 0;
        break;
    }
    case UI_BTN_TOGGLE_KEEP_PARENT:
        g_ui.keep_parent = g_ui.keep_parent ? 0 : 1;
        break;
    case UI_BTN_SPECIATION_PAGE:
        g_ui.speciation_page = b->option;
        break;
    case UI_BTN_OPEN_CODEX:
        g_ui.overlay = UI_OVL_CODEX;
        g_ui.ovl_t = 0.0f;
        break;
    case UI_BTN_OPEN_TREE:
        g_ui.overlay = UI_OVL_TREE;
        g_ui.ovl_t = 0.0f;
        break;
    case UI_BTN_OPEN_ACHIEVEMENT:
        g_ui.codex_page = 0;
        g_ui.overlay = UI_OVL_ACHIEVEMENT;
        g_ui.ovl_t = 0.0f;
        break;
    case UI_BTN_OPEN_MUT_LIST:
        g_ui.overlay = UI_OVL_MUT_LIST;
        g_ui.ovl_t = 0.0f;
        memset(g_ui.mut_scroll, 0, sizeof(g_ui.mut_scroll));
        break;
    case UI_BTN_TREE_NODE:
        /* 再点一次已选中的节点 = 取消选中，回到跟随主谱系。
         * 只改 g_ui，不碰 GameState —— 选中只是“看哪条路线”，不是玩法动作。 */
        g_ui.tree_sel = (g_ui.tree_sel == b->target_id) ? -1 : b->target_id;
        break;
    case UI_BTN_TREE_SKY:
        /* 空白区的按下由拖拽逻辑处理（见 ui_render），这里不发动作、不关弹层 */
        break;
    case UI_BTN_TREE_MODE:
        /* 只换几何来源，不动 GameState；镜头跟着落到新视图该看的位置 */
        g_ui.tree_mode = g_ui.tree_mode ? 0 : 1;
        screens_tree_focus(game, &g_ui.tree_zoom, &g_ui.tree_pan_x, &g_ui.tree_pan_y);
        break;
    case UI_BTN_TREE_RESET:
        screens_tree_focus(game, &g_ui.tree_zoom, &g_ui.tree_pan_x, &g_ui.tree_pan_y);
        break;
    case UI_BTN_CODEX_TAB:
        if (b->option < 0 || b->option >= UI_CODEX_TAB_COUNT) break;
        g_ui.codex_tab = b->option;
        g_ui.codex_page = 0;
        break;
    case UI_BTN_CODEX_PAGE: {
        int count = g_ui.overlay == UI_OVL_ACHIEVEMENT ? ua_achievement_count() : codex_count((CodexKind)g_ui.codex_tab);
        int last = count > 0 ? (count - 1) / UI_CODEX_PAGE_SIZE : 0;
        if (b->option >= 0 && b->option <= last) g_ui.codex_page = b->option;
        break;
    }
    case UI_BTN_CODEX_ENTRY: {
        const CodexEntry *entry = codex_entry((CodexKind)b->option, b->target_id);
        if (!entry) break;
        bool found = b->option == CODEX_SPECIES
                   ? (career_species_known(game,b->target_id))
                   : (career_mutation_known(game,b->target_id));
        if (!found) break;
        g_ui.codex_detail_kind = b->option;
        g_ui.codex_detail_id = b->target_id;
        g_ui.overlay = UI_OVL_CODEX_DETAIL;
        g_ui.ovl_t = 0.0f;
        break;
    }
    case UI_BTN_CODEX_BACK:
        g_ui.overlay = UI_OVL_CODEX;
        break;
    case UI_BTN_STORE_TAB:
        g_ui.store_tab = b->option;
        break;
    case UI_BTN_INFO_TAB:
        g_ui.info_tab = b->option;
        break;
    case UI_BTN_CLOSE_OVERLAY:
    case UI_BTN_BACKDROP:
        ui_dismiss_overlay();
        break;
    default:
        break;
    }
}

static void close_overlay_now(void)
{
    g_ui.overlay = UI_OVL_NONE;
    g_ui.ovl_t = 0.0f;
    /* 关掉就回到顶部：下次打开看到的是第一行，而不是上次停的位置 */
    memset(g_ui.mut_scroll, 0, sizeof(g_ui.mut_scroll));
}

void ui_dismiss_overlay(void)
{
    if (g_ui.overlay == UI_OVL_CODEX_DETAIL) g_ui.overlay = UI_OVL_CODEX;
    else close_overlay_now();
}

/* ================= 点击粒子（爽感系统） ================= */

void ui_fx_burst(Vector2 c, Color col, int count, float speed)
{
    if (count <= 0) return;
    for (int i = 0; i < count; ++i) {
        if (g_ui.fx_n >= UI_FX_MAX) {
            /* 池满：复用最老的槽位（环形覆盖），保证连点也不会“没反应” */
            g_ui.fx_n = 0;
        }
        UiFx *f = &g_ui.fx[g_ui.fx_n];
        float ang = ((float)rand() / (float)RAND_MAX) * 2.0f * PI;
        float v = speed * (0.35f + 0.65f * ((float)rand() / (float)RAND_MAX));
        f->x = c.x + cosf(ang) * 6.0f;
        f->y = c.y + sinf(ang) * 6.0f;
        f->vx = cosf(ang) * v;
        f->vy = sinf(ang) * v - speed * 0.25f;
        f->ttl = 0.55f + 0.55f * ((float)rand() / (float)RAND_MAX);
        f->t = 1.0f;
        f->size = 1.4f + 2.4f * ((float)rand() / (float)RAND_MAX);
        f->drag = 3.0f + 5.0f * ((float)rand() / (float)RAND_MAX);
        f->shape = (int)(rand() % 3);
        f->col = col;
        if ((rand() % 5) == 0) f->col = COL_TEXT;
        g_ui.fx_n++;
    }
}

void ui_fx_tick(float dt)
{
    for (int i = 0; i < g_ui.fx_n; ++i) {
        UiFx *f = &g_ui.fx[i];
        if (f->t <= 0.0f) continue;
        f->x += f->vx * dt;
        f->y += f->vy * dt;
        float k = 1.0f - f->drag * dt;
        if (k < 0.0f) k = 0.0f;
        f->vx *= k;
        f->vy = f->vy * k + 40.0f * dt;   /* 一点点重力，星火最后会“落下” */
        f->t -= dt / (f->ttl > 0.02f ? f->ttl : 0.02f);
        if (f->t < 0.0f) f->t = 0.0f;
    }
    /* 压缩：全部熄灭后清空计数，避免每帧遍历 96 个空槽 */
    int alive = 0;
    for (int i = 0; i < g_ui.fx_n; ++i) {
        if (g_ui.fx[i].t > 0.0f) g_ui.fx[++alive - 1] = g_ui.fx[i];
    }
    g_ui.fx_n = alive;
}

void ui_fx_draw(Vector2 c, float radius)
{
    if (g_ui.fx_n <= 0) return;
    BeginBlendMode(BLEND_ADDITIVE);
    for (int i = 0; i < g_ui.fx_n; ++i) {
        const UiFx *f = &g_ui.fx[i];
        if (f->t <= 0.0f) continue;
        float dx = f->x - c.x, dy = f->y - c.y;
        float d2 = dx * dx + dy * dy;
        float a = f->t * f->t;
        /* 出了培养皿就淡掉：粒子是皿里的东西，不该糊到面板外面 */
        float lim = radius * 1.10f;
        if (d2 > lim * lim) a *= 0.35f;

        if (f->shape == 0) {
            DrawCircleV((Vector2){ f->x, f->y }, f->size * (0.4f + 0.6f * f->t),
                        Fade(f->col, 0.95f * a));
        } else if (f->shape == 1) {
            float len = f->size * 2.6f * (0.3f + 0.7f * f->t);
            DrawLineEx((Vector2){ f->x - len, f->y }, (Vector2){ f->x + len, f->y }, 1.2f,
                       Fade(f->col, 0.75f * a));
            DrawLineEx((Vector2){ f->x, f->y - len }, (Vector2){ f->x, f->y + len }, 1.2f,
                       Fade(f->col, 0.75f * a));
        } else {
            /* 拖尾：沿速度方向的反方向拉一条短线 */
            float vx = f->vx, vy = f->vy;
            float m = sqrtf(vx * vx + vy * vy) + 1e-3f;
            float len = f->size * 2.2f;
            DrawLineEx((Vector2){ f->x, f->y },
                       (Vector2){ f->x - vx / m * len, f->y - vy / m * len }, 1.4f,
                       Fade(f->col, 0.85f * a));
        }
    }
    EndBlendMode();
}

/* 点击时统一触发：膨胀 + 星火 + 闪光 + 音效 */
static void click_feedback(void)
{
    g_ui.punch = 1.0f;
    g_ui.flash = 0.9f;
    g_ui.press_anim = 1.0f;
    ui_fx_burst((Vector2){ 194.0f, 322.0f }, COL_ATP, 18, 150.0f);
    play_sfx(SFX_CLICK, 1.0f);
}

/* ================= 产出曲线采样 / 成就监听 ================= */

#define HIST_N 72
#define HIST_DT 0.25f

/* 每 0.25 秒记一次三条资源的存量，环形滚动。第一次调用先把整条铺平，
 * 面板一出现就是“满的曲线”，之后新点从右边挤进来。 */
static void hist_sample(const GameState *game, float dt)
{
    double cur[3] = { game->run.atp, game->run.biomass, game->run.dna };

    if (g_ui.hist_n <= 0) {
        for (int s = 0; s < 3; ++s)
            for (int i = 0; i < HIST_N; ++i) g_ui.hist[s][i] = (float)cur[s];
        g_ui.hist_n = HIST_N;
        g_ui.hist_acc = 0.0f;
        return;
    }

    g_ui.hist_acc += dt;
    if (g_ui.hist_acc < HIST_DT) return;
    g_ui.hist_acc = 0.0f;

    for (int s = 0; s < 3; ++s) {
        memmove(&g_ui.hist[s][0], &g_ui.hist[s][1], (size_t)(HIST_N - 1) * sizeof(float));
        g_ui.hist[s][HIST_N - 1] = (float)cur[s];
    }
}

/* 成就解锁 → 一条提示。不写 GameState，只比对 ua_achievement_unlocked。
 * 成就条数由 data/achievements.h 决定，这里按 ach_seen 的容量夹一下，
 * 表加条目时不必回来改循环上限。 */
static void check_achievements(const GameState *game)
{
    static bool primed = false;
    const int cap = (int)(sizeof g_ui.ach_seen / sizeof g_ui.ach_seen[0]);
    int n = ua_achievement_count();
    if (n > cap) n = cap;

    for (int i = 0; i < n; ++i) {
        bool un = ua_achievement_unlocked(game, i);
        if (un && !g_ui.ach_seen[i]) {
            g_ui.ach_seen[i] = 1;
            if (primed) {
                char msg[192];
                snprintf(msg, sizeof(msg), "成就解锁：%s", ua_achievement_name(i));
                toast(msg, false, 3.2f);
                play_sfx(SFX_ACHIEVE, 1.0f);
            }
        } else if (!un) {
            g_ui.ach_seen[i] = 0;
        }
    }
    primed = true;
}

/* ================= 生命周期 ================= */

void ui_init(void)
{
    memset(&g_ui, 0, sizeof(g_ui));
    g_ui.screen = UI_SCREEN_MAIN;
    g_ui.overlay = UI_OVL_NONE;
    g_ui.hot = -1;
    g_ui.pressed = -1;
    g_ui.last_phase = -1;
    g_ui.tree_sel = -1;
    /* 星图默认开在**树状**：14 列一列一阶段，横向越右越晚，打开就能看出
     * 「谁是谁的祖辈」。环状仍可从顶栏「环状」按钮或星图内按 L 切回。
     * tree_mode 必须在 memset 之后显式写 1 —— 否则默认 0 = 环状，
     * 玩家得先找到切换按钮才知道有树状这回事。
     * zoom 同理必须显式设：memset 归零会让整张图塌成一个点。树状全览取
     * 0.34（2940×1674 按画框高度算出来），环状才是 1.0。 */
    g_ui.tree_mode = 1;
    g_ui.tree_zoom = 0.34f;
    g_ui.prev_env_id = -1;
    g_ui.crisis_env = -1;

    if (emb_any()) TraceLog(LOG_INFO, "UI: single-file build, assets embedded");
    ui_font_init();

    g_ss = 0;
    canvas_ensure(compute_ss());

    if (IsAudioDeviceReady()) {
        /* 音效：逐个独立加载，缺一个不影响其余。
         * g_audio 只要**任意一个**加载成功就为真 —— 拿某一个（比如 click）
         * 当总开关的话，它单独缺失就会把整套静掉，而玩家只会以为"音效坏了"。 */
        int loaded = 0;
        for (int i = 0; i < SFX_COUNT; ++i) {
            g_sfx[i] = load_sound(k_sfx[i].id, k_sfx[i].path);
            g_sfx_last[i] = -100.0f;   /* 负值 = 从未播过，首次不受 gap 限制 */
            if (IsSoundValid(g_sfx[i])) {
                SetSoundVolume(g_sfx[i], k_sfx[i].vol);
                g_audio = true;
                ++loaded;
            }
        }
        /* 一行可核对的总数：单文件版掉任何一个 wav 都会在这里露出来，
         * 而不是等玩家发现"某个操作没声音"（那种 bug 很难被规范化描述）。 */
        TraceLog(LOG_INFO, "UI: sfx %d/%d loaded%s", loaded, SFX_COUNT,
                 emb_any() ? " (embedded)" : "");

        /* BGM：load 失败就静默跳过，不拖累音效。
         * looping 必须显式打开 —— Music 默认只播一遍，32 秒后游戏就哑了。 */
        g_bgm = load_music(EMB_BGM, "assets/bgm/main.wav");
        if (IsMusicValid(g_bgm)) {
            g_bgm.looping = true;
            SetMusicVolume(g_bgm, g_bgm_vol);
            PlayMusicStream(g_bgm);
            g_bgm_ok = true;
            TraceLog(LOG_INFO, "UI: bgm %.1fs loop loaded%s", GetMusicTimeLength(g_bgm),
                     emb_any() ? " (embedded)" : "");
        } else {
            TraceLog(LOG_WARNING, "UI: bgm missing, music disabled");
        }
    }

    toast("点击培养皿开始积累 ATP", false, 3.0f);
}

void ui_shutdown(void)
{
    if (g_bgm_ok) {
        if (IsMusicValid(g_bgm)) UnloadMusicStream(g_bgm);
        g_bgm_ok = false;
    }
    if (g_audio) {
        for (int i = 0; i < SFX_COUNT; ++i)
            if (IsSoundValid(g_sfx[i])) UnloadSound(g_sfx[i]);
    }
    atm_shutdown();
    if (IsRenderTextureValid(g_canvas)) UnloadRenderTexture(g_canvas);
    g_ss = 0;
    ui_font_shutdown();
}

int ui_should_close(void)
{
    return WindowShouldClose() ? 1 : 0;
}

void ui_session_reset(const GameState *game) {
    float time=g_ui.time;memset(&g_ui,0,sizeof g_ui);g_ui.time=time;
    g_ui.hot=g_ui.pressed=-1;g_ui.tree_sel=-1;g_ui.tree_mode=1;g_ui.tree_zoom=0.34f;
    g_ui.prev_env_id=g_ui.crisis_env=-1;g_ui.last_phase=-1;
    g_ui.screen=screen_from_phase(game->phase);g_hot_prev=-1;
    for(int i=0;i<ua_achievement_count()&&i<(int)(sizeof g_ui.ach_seen/sizeof g_ui.ach_seen[0]);i++)g_ui.ach_seen[i]=ua_achievement_unlocked(game,i);
}

/* ================= 每帧输入 ================= */

static void fire(int index, const GameState *game, GameAction *out, bool *has_action)
{
    UiButton *b = &g_ui.layout.items[index];
    if (b->id == UI_BTN_NONE) return;
    g_ui.pressed = index;

    if (action_needs_game(b->id)) {
        fill_action(b, out);
        *has_action = true;
        if (b->id == UI_BTN_OPEN_MUTATION) {
            g_ui.overlay = UI_OVL_MUTATION;
            g_ui.ovl_t = 0.0f;
        }
    } else {
        ui_handle_local_button(b, game);
    }

    if (b->id == UI_BTN_CLICK) click_feedback();
    else play_sfx(sfx_for_button(b->id), 1.0f);
}

bool ui_update(const GameState *game, GameAction *pending_action)
{
    bool has_action = false;
    if (pending_action) memset(pending_action, 0, sizeof(*pending_action));

    input_begin_frame();

    hist_sample(game, GetFrameTime());
    check_achievements(game);

    /* 阶段变化 → 切页面并关弹层（phase 是唯一权威） */
    UiScreen want = screen_from_phase(game->phase);
    if (want != g_ui.screen) {
        g_ui.screen = want;
        close_overlay_now();
    }
    if (g_ui.last_phase != (int)game->phase) {
        g_ui.last_phase = (int)game->phase;
    }

    /* 候选被清除（选择成功 / 分化 / 新轮）→ 自动收起突变弹层 */
    static bool prev_offer_active = false;
    if (prev_offer_active && !game->run.mutation_offer.active && g_ui.overlay == UI_OVL_MUTATION) {
        close_overlay_now();
    }
    prev_offer_active = game->run.mutation_offer.active;

    screens_build(&g_ui.layout, game, &g_ui);
    g_ui.hot = input_hit_topmost(&g_ui.layout, &g_ui);

    /* 悬停音：只在指针**进入**一个可用按钮的那一帧响，不是每帧。
     * 排除培养皿（它有自己的采集反馈，悬停也响会掩盖点击）、星图节点与空白区
     * （划一圈会密密麻麻）、遮罩（它只用来点空白关闭，没有"悬停"语义）。 */
    if (g_ui.hot != g_hot_prev) {
        if (g_ui.hot >= 0) {
            const UiButton *hb = &g_ui.layout.items[g_ui.hot];
            if (hb->enabled && hb->id != UI_BTN_NONE && hb->id != UI_BTN_BACKDROP
                && hb->id != UI_BTN_CLICK && hb->id != UI_BTN_TREE_NODE
                && hb->id != UI_BTN_TREE_SKY)
                play_sfx(SFX_HOVER, 1.0f);
        }
        g_hot_prev = g_ui.hot;
    }

    /* ---- 滚轮：星图缩放（以鼠标为锚点，指到哪个节点放大后它还在指针下） ---- */
    if (g_ui.overlay == UI_OVL_TREE) {
        float wheel = input_wheel();
        if (wheel != 0.0f) {
            Vector2 m = input_mouse_virtual();
            Vector2 c = screens_tree_center();
            float old = g_ui.tree_zoom;
            float nz = old * (1.0f + wheel * 0.12f);
            if (nz < 0.75f) nz = 0.75f;
            if (nz > 2.80f) nz = 2.80f;
            if (nz != old) {
                float tx = m.x - c.x - g_ui.tree_pan_x;
                float ty = m.y - c.y - g_ui.tree_pan_y;
                g_ui.tree_pan_x += tx - tx * (nz / old);
                g_ui.tree_pan_y += ty - ty * (nz / old);
                g_ui.tree_zoom = nz;
            }
        }
    }

    /* ---- 滚轮：突变图谱翻格子。
     * 指针必须落在某个物种盒子的网格里才生效 —— 两栏并排时，滚哪一栏由鼠标位置决定，
     * 不会把另一栏一起滚走。这里只改 UI 侧偏移，不碰 GameState。 */
    if (g_ui.overlay == UI_OVL_MUT_LIST) {
        float wheel = input_wheel();
        if (wheel != 0.0f) {
            MutListScroll t = screens_mut_list_scroll_target(game, input_mouse_virtual());
            if (t.slot >= 0 && t.slot < MAX_ACTIVE_SPECIES && t.max_scroll > 0.0f) {
                float v = g_ui.mut_scroll[t.slot] - wheel * t.row_h;
                if (v < 0.0f) v = 0.0f;
                if (v > t.max_scroll) v = t.max_scroll;
                g_ui.mut_scroll[t.slot] = v;
            }
        }
    }

    /* ---- 星图拖拽平移：只有从空白区按下才算拖，点节点仍是选中 ---- */
    if (g_ui.overlay == UI_OVL_TREE) {
        if (input_click_pressed() && g_ui.hot >= 0
            && g_ui.layout.items[g_ui.hot].id == UI_BTN_TREE_SKY) {
            g_ui.tree_dragging = true;
        }
        if (g_ui.tree_dragging && input_click_down()) {
            Vector2 d = input_mouse_delta();
            g_ui.tree_pan_x += d.x;
            g_ui.tree_pan_y += d.y;
        }
        if (!input_click_down()) g_ui.tree_dragging = false;

        /* 夹住平移量：186 个节点的星图很容易一拖就拖到画框外 */
        float lim = screens_tree_pan_limit(game);
        if (g_ui.tree_pan_x > lim) g_ui.tree_pan_x = lim;
        if (g_ui.tree_pan_x < -lim) g_ui.tree_pan_x = -lim;
        if (g_ui.tree_pan_y > lim) g_ui.tree_pan_y = lim;
        if (g_ui.tree_pan_y < -lim) g_ui.tree_pan_y = -lim;
    } else {
        g_ui.tree_dragging = false;
    }

    /* 鼠标 */
    if (input_click_pressed()) {
        if (g_ui.hot >= 0) {
            UiButton *b = &g_ui.layout.items[g_ui.hot];
            if (b->enabled) {
                fire(g_ui.hot, game, pending_action, &has_action);
            } else {
                /* 点了但不可用：规则层还没经过，所以这里直接拒绝；
                 * 已经过了规则层才被拒的情况在 ui_notify_result 的失败分支里补。 */
                play_sfx(SFX_DENY, 0.85f);
                if (b->id == UI_BTN_CODEX_ENTRY)
                    toast("尚未发现该条目，继续探索后收录", false, 2.0f);
                else if (b->id == UI_BTN_CODEX_PAGE)
                    toast("已经到达这一侧的最后一页", false, 1.5f);
                else toast("条件不足：资源不够或前置未满足", true, 2.0f);
            }
        }
    }

    /* F2 = 静音开关。放在所有界面判断之前：玩家在任何位置想静音都该立刻生效，
     * 而不是"先关掉弹层才能静音"。
     * 为什么不是 M：M 已经被"打开突变面板"占用了（见下面主界面的快捷键），
     * 而字母键 A/V/C/T/E/B 全都有主。F2 是功能键，不会和任何游戏操作撞。
     * 静音状态下不能再靠 play_sfx 给反馈（它自己会 return），所以用 toast。 */
    if (!g_app.profile && input_key_pressed(KEY_F2)) {
        g_user_mute = !g_user_mute;
        toast(g_user_mute ? "已静音（F2 键恢复）" : "声音已恢复", false, 1.6f);
        if (!g_user_mute) play_sfx(SFX_TAB, 1.0f);
    }

    /* 键盘快捷键 */
    if (g_ui.overlay != UI_OVL_NONE) {
        if (input_key_pressed(KEY_ESCAPE)) { play_sfx(SFX_CLOSE, 1.0f); ui_dismiss_overlay(); }
        else if (g_ui.overlay == UI_OVL_TREE && input_key_pressed(KEY_L)) {
            g_ui.tree_mode = g_ui.tree_mode ? 0 : 1;
            screens_tree_focus(game, &g_ui.tree_zoom, &g_ui.tree_pan_x, &g_ui.tree_pan_y);
            play_sfx(SFX_TAB, 1.0f);
        }
    } else if (g_ui.screen == UI_SCREEN_MAIN) {
        if (input_key_pressed(KEY_SPACE)) {
            if (pending_action) { pending_action->type = ACTION_CLICK_ATP; has_action = true; }
            click_feedback();
        }
        int up = -1;
        if (input_key_pressed(KEY_ONE) || input_key_pressed(KEY_KP_1)) up = 0;
        if (input_key_pressed(KEY_TWO) || input_key_pressed(KEY_KP_2)) up = 1;
        if (input_key_pressed(KEY_THREE) || input_key_pressed(KEY_KP_3)) up = 2;
        if (up >= 0) {
            for (int i = 0; i < g_ui.layout.count; ++i) {
                UiButton *b = &g_ui.layout.items[i];
                if (b->id == UI_BTN_UPGRADE && b->target_id == up && b->enabled && pending_action) {
                    fill_action(b, pending_action);
                    has_action = true;
                    play_sfx(SFX_BUY, 1.0f);
                    break;
                }
            }
        }
        if (pending_action && (input_key_pressed(KEY_FOUR) || input_key_pressed(KEY_FIVE) || input_key_pressed(KEY_SIX))) {
            pending_action->type = input_key_pressed(KEY_FOUR) ? ACTION_BUY_CAPACITY
                                 : input_key_pressed(KEY_FIVE) ? ACTION_BUY_RESERVE : ACTION_BUY_SUB_UPGRADE;
            pending_action->target_species_slot = 0;
            has_action = true;
        }
        if (input_key_pressed(KEY_M)) {
            g_ui.overlay = UI_OVL_MUTATION;
            g_ui.ovl_t = 0.0f;
            if (pending_action) { pending_action->type = ACTION_GENERATE_MUTATION_OFFER; has_action = true; }
        }
        if (pending_action && input_key_pressed(KEY_SEVEN)) {
            pending_action->type = ACTION_BUY_INSIGHT;
            has_action = true;
        }
        if (pending_action && input_key_pressed(KEY_B)) {
            pending_action->type = ACTION_COLLECT_BUFF;
            has_action = true;
        }
        if (input_key_pressed(KEY_E)) {
            if (pending_action) { pending_action->type = ACTION_OPEN_END_ERA; has_action = true; }
        }
        if (input_key_pressed(KEY_T)) {
            g_ui.overlay = UI_OVL_TREE;
            g_ui.ovl_t = 0.0f;
            play_sfx(SFX_OPEN, 1.0f);
        }
        if (input_key_pressed(KEY_C)) {
            g_ui.overlay = UI_OVL_CODEX;
            g_ui.ovl_t = 0.0f;
            play_sfx(SFX_OPEN, 1.0f);
        }
        if (input_key_pressed(KEY_V)) {
            g_ui.overlay = UI_OVL_MUT_LIST;
            g_ui.ovl_t = 0.0f;
            play_sfx(SFX_OPEN, 1.0f);
        }
        if (input_key_pressed(KEY_A)) {
            g_ui.overlay = UI_OVL_ACHIEVEMENT;
            g_ui.ovl_t = 0.0f;
            play_sfx(SFX_OPEN, 1.0f);
        }
        if (input_key_pressed(KEY_TAB)) {
            g_ui.store_tab = g_ui.store_tab ? 0 : 1;
            play_sfx(SFX_TAB, 1.0f);
        }
    }

    /* 鼠标指针 */
    if (g_ui.hot >= 0 && g_ui.layout.items[g_ui.hot].enabled
        && g_ui.layout.items[g_ui.hot].id != UI_BTN_NONE
        && g_ui.layout.items[g_ui.hot].id != UI_BTN_BACKDROP) SetMouseCursor(MOUSE_CURSOR_POINTING_HAND);
    else SetMouseCursor(MOUSE_CURSOR_DEFAULT);

    g_ui.pressed = -1;
    return has_action;
}

/* ================= 结果反馈 ================= */

void ui_notify_result(const GameState *game, GameAction action, ActionResult result)
{
    char msg[192];
    double a = result.amount_spent;

    if (result.code == ACTION_OK) {
        switch (action.type) {
        case ACTION_CLICK_ATP: {
            /* 采集反馈走皿上的漂浮数字，不进全局提示条 */
            int slot = g_ui.gain_slot++ % 3;
            /* Clicks earn ATP; amount_spent is zero for this action. */
            g_ui.gain_val[slot] = ua_click_atp(game);
            g_ui.gain_t[slot] = 1.0f;
            break;
        }
        case ACTION_BUY_RUN_UPGRADE:
            toast("升级完成", false, 1.4f);
            break;
        case ACTION_COLLECT_BUFF:
            toast("已领取随机奖励", false, 2.0f);
            break;
        case ACTION_BUY_INSIGHT:
            toast("洞见升级完成，全产率提升", false, 2.0f);
            break;
        case ACTION_GENERATE_MUTATION_OFFER:
            toast("候选已生成：本次选择的候选不会刷新", false, 2.4f);
            break;
        case ACTION_CHOOSE_MUTATION: {
            const char *name = ua_mutation_name(result.affected_id);
            snprintf(msg, sizeof(msg), "获得突变：%s", name);
            toast(msg, false, 2.6f);
            play_sfx(SFX_MUTATE, 1.0f);
            break;
        }
        case ACTION_SPECIATE: {
            const char *name = ua_species_name(result.affected_id);
            snprintf(msg, sizeof(msg), "分化成功：%s", name);
            toast(msg, false, 2.6f);
            play_sfx(SFX_SPECIATE, 1.0f);
            break;
        }
        case ACTION_OPEN_END_ERA:
            toast("已暂停模拟，确认前可以随时返回", false, 2.2f);
            break;
        case ACTION_CANCEL_END_ERA:
            toast("已返回本轮，进度没有任何变化", false, 1.8f);
            break;
        case ACTION_CONFIRM_END_ERA: {
            char num[32];
            ui_fmt_num(a, num, (int)sizeof(num));
            snprintf(msg, sizeof(msg), "结算完成：+%s EP", num);
            toast(msg, false, 3.0f);
            play_sfx(SFX_ERA, 1.0f);
            break;
        }
        case ACTION_BUY_LEGACY: {
            const char *name = ua_legacy_name(result.affected_id);
            snprintf(msg, sizeof(msg), "%s 强化成功", name);
            toast(msg, false, 2.0f);
            break;
        }
        case ACTION_START_NEW_RUN:
            toast("新的纪元开始：资源与突变已重置", false, 3.0f);
            break;
        default:
            break;
        }
        return;
    }

    /* 规则层拒绝：资源不足 / 前置未满足 / 已满级。
     * 前面按下时已经播过"按下"音，这里补一声闷哼，听感上是"叮——不行"。 */
    play_sfx(SFX_DENY, 1.0f);
    switch (result.code) {
    case ACTION_INVALID_PHASE:       toast("当前阶段不能执行该操作", true, 2.0f); break;
    case ACTION_INVALID_TARGET:      toast("目标无效", true, 2.0f); break;
    case ACTION_NOT_ENOUGH_ATP:      toast("ATP 不足", true, 1.8f); break;
    case ACTION_NOT_ENOUGH_BIOMASS:  toast("生物量不足", true, 1.8f); break;
    case ACTION_NOT_ENOUGH_DNA:      toast("DNA 不足", true, 1.8f); break;
    case ACTION_NOT_ENOUGH_EP:       toast("Evolution Points 不足", true, 1.8f); break;
    case ACTION_NOT_ENOUGH_KNOWLEDGE: toast("理念不足", true, 1.8f); break;
    case ACTION_REQUIREMENT_NOT_MET: toast("前置条件未满足", true, 2.2f); break;
    case ACTION_LEVEL_MAXED:
        /* v10 P0-25：储备触底给一个明确结局，而不是一句泛泛的“满级” */
        if (action.type == ACTION_BUY_RESERVE) {
            toast("应急储备已触底：减伤 80%，无需再投入", true, 2.6f);
        } else {
            toast("已经满级", true, 1.8f);
        }
        break;
    case ACTION_ALREADY_CLAIMED:     toast("本轮奖励已经领取过", true, 2.2f); break;
    default:                         toast("操作未生效", true, 1.8f); break;
    }
    (void)game;
}

/* ================= 绘制 ================= */

/* 提示条：底栏右侧空白带，右对齐到内容右边距。
 * 三个动作按钮 16..660，提示条 680..1264 —— 两者永不重叠；
 * 提示条出现时底栏的键位提示会隐藏（screens.c 里判断 toast_t）。 */
static void draw_toast(void)
{
    if (g_ui.toast_t <= 0.0f || !g_ui.toast[0]) return;

    float alpha = 1.0f;
    if (g_ui.toast_t < 0.35f) alpha = g_ui.toast_t / 0.35f;

    float size = F_BODY;
    float w = ui_text_w(g_ui.toast, size) + 54.0f;
    float max_w = 1264.0f - 680.0f;
    if (w > max_w) {
        size = F_CAPTION;
        w = ui_text_w(g_ui.toast, size) + 46.0f;
        if (w > max_w) w = max_w;
    }
    Rectangle r = { 1264.0f - w, 660.0f, w, 48.0f };

    Color bd = g_ui.toast_bad ? COL_BAD : COL_ACCENT;
    Color bg = g_ui.toast_bad ? COL_BAD_SURFACE : COL_ACCENT_SURFACE;
    ui_panel(r, R_BTN, Fade(bg, 0.92f * alpha), Fade(bd, 0.75f * alpha));
    DrawCircleV((Vector2){ r.x + 16.0f, r.y + 24.0f }, 4.0f, Fade(bd, alpha));
    ui_text(g_ui.toast, r.x + 27.0f, r.y + (r.height - size) * 0.5f - 1.0f, size,
            Fade(COL_TEXT, alpha));
}

/* ================= 危机监听 ================= */

/* 抖屏幅度（逻辑像素）。陨石最狠，其次是太阳耀斑；生态类的只是“轻轻一震”。 */
static float crisis_shake_amp(int env)
{
    switch (env) {
    case ENV_METEOR_IMPACT:   return 15.0f;
    case ENV_SOLAR_FLARE:     return 9.0f;
    case ENV_TOXIC_BLOOM:     return 5.0f;
    case ENV_GLOBAL_WARMING:
    case ENV_GLOBAL_COOLING:  return 4.0f;
    default:                  return 6.0f;
    }
}

/* 只在“环境 id 发生变化且新环境是危机”的那一帧触发一次。
 * 中途读档读到危机里也不补演（prev_env_id 未初始化时只记基线）。 */
static void crisis_watch(const GameState *game)
{
    if (game->phase != PHASE_RUNNING) {
        g_ui.prev_env_id = -1;
        return;
    }
    int env = game->run.current_environment_id;
    if (g_ui.prev_env_id < 0) { g_ui.prev_env_id = env; return; }
    if (env == g_ui.prev_env_id) return;
    g_ui.prev_env_id = env;

    double rem = 0.0, tot = 1.0;
    bool in_event = false;
    ua_environment_timer(game, &rem, &tot, &in_event);
    if (!in_event || !ua_environment_is_crisis(env)) return;

    g_ui.crisis_env = env;
    g_ui.crisis_t = 2.2f;
    g_ui.shake = 1.0f;
    g_ui.crisis_flash = 1.0f;

    char msg[96];
    snprintf(msg, sizeof(msg), "危机：%s", ua_environment_name(env));
    toast(msg, true, 3.0f);
    play_sfx(SFX_CRISIS, 1.0f);
}

void ui_render(const GameState *game, const ActionResult *last_result)
{
    float dt = GetFrameTime();
    if (dt > 0.12f) dt = 0.12f;

    g_ui.time += dt;
    if (g_ui.toast_t > 0.0f) g_ui.toast_t -= dt;

    /* BGM 先于一切图形：它要按危机状态调整音量/音高，
     * 而危机状态在这一帧里会被 crisis_watch() 改写，所以放在最前面读的是
     * 上一帧的结果 —— 差一帧（16ms）在听感上完全不可察。 */
    bgm_update(app_shell()?NULL:game, dt);

    /* 采集浮字：1 → 0 走完约 0.7s */
    for (int i = 0; i < 3; ++i) {
        if (g_ui.gain_t[i] > 0.0f) g_ui.gain_t[i] -= dt * 1.45f;
        if (g_ui.gain_t[i] < 0.0f) g_ui.gain_t[i] = 0.0f;
    }
    /* 膨胀回弹：0.35s 内从 1 掉到 0，衰减指数让“弹”更有弹性 */
    if (g_ui.punch > 0.0f) {
        g_ui.punch -= dt * 2.9f;
        if (g_ui.punch < 0.0f) g_ui.punch = 0.0f;
    }
    if (g_ui.press_anim > 0.0f) g_ui.press_anim -= dt * 2.2f;
    if (g_ui.press_anim < 0.0f) g_ui.press_anim = 0.0f;
    if (g_ui.flash > 0.0f) g_ui.flash -= dt * 3.4f;
    if (g_ui.flash < 0.0f) g_ui.flash = 0.0f;
    /* 危机演出的两条包络：演出本体降得慢（看得见），闪光降得快（一下就过） */
    if (g_ui.crisis_t > 0.0f) {
        g_ui.crisis_t -= dt * 1.15f;
        if (g_ui.crisis_t < 0.0f) g_ui.crisis_t = 0.0f;
    }
    if (g_ui.crisis_flash > 0.0f) {
        g_ui.crisis_flash -= dt * 1.8f;
        if (g_ui.crisis_flash < 0.0f) g_ui.crisis_flash = 0.0f;
    }

    if(!app_shell())crisis_watch(game);

    ui_fx_tick(dt);

    if (g_ui.overlay != UI_OVL_NONE) {
        g_ui.ovl_t += dt * 7.0f;
        if (g_ui.ovl_t > 1.0f) g_ui.ovl_t = 1.0f;
    } else {
        g_ui.ovl_t = 0.0f;
    }

    for (int i = 0; i < g_ui.layout.count; ++i) {
        UiButton *b = &g_ui.layout.items[i];
        float target = (g_ui.pressed >= 0 && &g_ui.layout.items[g_ui.pressed] == b) ? 1.0f : 0.0f;
        b->press += (target - b->press) * (dt * 14.0f);
    }

    input_begin_frame();

    /* 窗口尺寸变了 → 按新 SS 重建画布 */
    canvas_ensure(compute_ss());

    BeginTextureMode(g_canvas);
    ClearBackground(COL_BG_DEEP);
    BeginMode2D(ui_camera());
    /* z 序：静态星云 → 页面内容 → 提示条 → 前景暗角 */
    atm_draw_static();
    if(app_shell())app_draw();
    else { screens_draw(game, &g_ui, last_result); if(g_app.profile&&app_playing())app_draw_hud(); }
    draw_toast();
    atm_draw_vignette();
    EndMode2D();
    EndTextureMode();

    float scale = input_ui_scale();
    float ox = input_ui_off_x();
    float oy = input_ui_off_y();

    /* 抖屏：整帧平移。dst 同时向外撑开，避免平移时露出黑边。
     * 这里不重画任何内容 —— 只是把已经合成好的画布整体挪几个像素，
     * 所以 DOM 式布局不会因为抖而错位。 */
    float sx = 0.0f, sy = 0.0f;
    if (g_ui.crisis_t > 0.0f && g_ui.crisis_env >= 0) {
        float k = g_ui.crisis_t / 2.2f;
        k = k * k;
        float amp = crisis_shake_amp(g_ui.crisis_env) * k;
        float t = g_ui.time;
        sx = (sinf(t * 57.0f) + 0.45f * sinf(t * 31.0f)) * amp;
        sy = (cosf(t * 49.0f) + 0.45f * cosf(t * 67.0f)) * amp;
    }
    float sxd = sx * scale, syd = sy * scale;
    float pad = fmaxf(fabsf(sxd), fabsf(syd)) + 1.0f;

    BeginDrawing();
    ClearBackground(COL_BG_DEEP);
    Rectangle src = { 0.0f, 0.0f, (float)(UI_W * g_ss), -(float)(UI_H * g_ss) };
    Rectangle dst = { ox + sxd - pad, oy + syd - pad,
                      (float)UI_W * scale + pad * 2.0f, (float)UI_H * scale + pad * 2.0f };
    DrawTexturePro(g_canvas.texture, src, dst, (Vector2){ 0.0f, 0.0f }, 0.0f, WHITE);
    EndDrawing();
}

/* ================= 调试入口 ================= */

void ui_debug_force(UiScreen screen, UiOverlay overlay)
{
    g_ui.screen = screen;
    g_ui.overlay = overlay;
    g_ui.ovl_t = overlay != UI_OVL_NONE ? 1.0f : 0.0f;
    memset(g_ui.mut_scroll, 0, sizeof(g_ui.mut_scroll));
}

bool ui_debug_map_button(int id, int target, int option, GameAction *out)
{
    UiButton b;
    memset(&b, 0, sizeof(b));
    b.id = (UiButtonId)id;
    b.target_id = target;
    b.option = option;
    if (!action_needs_game(b.id)) return false;
    fill_action(&b, out);
    return true;
}

void ui_debug_set_codex_tab(int tab) { g_ui.codex_tab = tab; }
void ui_debug_set_codex_detail(int kind, int id)
{
    g_ui.overlay = UI_OVL_CODEX_DETAIL;
    g_ui.codex_detail_kind = kind;
    g_ui.codex_detail_id = id;
}
void ui_debug_set_keep_parent(int v) { g_ui.keep_parent = v; }
void ui_debug_set_store_tab(int tab) { g_ui.store_tab = tab; }
void ui_debug_set_info_tab(int tab) { g_ui.info_tab = tab; }

/* 截图用：把某一栏的滚动偏移钉在指定像素（draw 侧仍会按内容夹取，
 * 所以传一个很大的值就等于“滚到底”）。 */
void ui_debug_set_mut_scroll(int slot, float v)
{
    if (slot < 0 || slot >= MAX_ACTIVE_SPECIES) return;
    g_ui.mut_scroll[slot] = v;
}

/* 截图用：模拟一次采集成功。gain_t 固定在 0.62，浮字停在“刚冒出来”的高度；
 * 粒子的 t 也定格在半程，PNG 里能看到完整的星火形状。 */
void ui_debug_poke_click(double gain)
{
    if (gain < 0.0) {
        for (int i = 0; i < 3; ++i) g_ui.gain_t[i] = 0.0f;
        g_ui.flash = 0.0f;
        g_ui.press_anim = 0.0f;
        g_ui.punch = 0.0f;
        g_ui.fx_n = 0;
        return;
    }
    g_ui.gain_val[0] = gain;
    g_ui.gain_t[0] = 0.62f;
    g_ui.flash = 0.55f;
    g_ui.press_anim = 0.65f;
    g_ui.punch = 0.55f;

    ui_fx_burst((Vector2){ 194.0f, 322.0f }, COL_ATP, 26, 190.0f);
    /* 手工把粒子推进 0.18s：导出瞬间正好是“炸开但还没落地”的最佳形态 */
    for (int i = 0; i < g_ui.fx_n; ++i) {
        UiFx *f = &g_ui.fx[i];
        f->x += f->vx * 0.18f;
        f->y += f->vy * 0.18f;
        f->t = 0.72f;
    }
}

void ui_debug_poke_toast(const char *text, bool bad) { toast(text, bad, 6.0f); }

void ui_debug_poke_crisis(int env_id, float t)
{
    g_ui.crisis_env = env_id;
    g_ui.crisis_t = t;
    g_ui.crisis_flash = 1.0f;
    g_ui.shake = 1.0f;
    g_ui.prev_env_id = env_id;   /* 免得下一帧 crisis_watch 又触发一次 */
}

/* 画布 → PNG。alpha 强制不透明的理由见下方注释（12 版遗留 bug）。 */
static void export_canvas(const char *path)
{
    Image image = LoadImageFromTexture(g_canvas.texture);
    ImageFlipVertical(&image);

    /* ⚠ 必须把 alpha 强制为 255。
     * 画布是 RGBA 帧缓冲：凡是 alpha<1 的层（暗角、柔光、玻璃渐变）都会按
     * dstA = srcA² + dstA(1-srcA) 拉低画布自身的 alpha。窗口里这层会再和黑底
     * 合成，看不出问题；但导出的 PNG 带着半透明像素，看图器会把它们和**白色**
     * 背景合成 —— 整张 4K 图会变成一层灰雾，颜色全部失真（这是 12 版遗留 bug）。 */
    if (image.format == PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) {
        unsigned char *px = (unsigned char *)image.data;
        int n = image.width * image.height;
        for (int i = 0; i < n; ++i) px[i * 4 + 3] = 255;
    }

    ExportImage(image, path);
    UnloadImage(image);
}

void ui_debug_capture(const GameState *game, const char *path)
{
    g_ui.time = 2.0f;
    screens_build(&g_ui.layout, game, &g_ui);
    g_ui.hot = -1;

    /* --shot 模式下 SS 由命令行强制（默认 3）→ 3840×2160 真 4K */
    canvas_ensure(compute_ss());
    atm_ensure();

    /* ⚠ 必须与 ui_render() 的 z 序逐字一致：谁漏在上面，就是“玩家看得见、PNG 里没有” */
    BeginTextureMode(g_canvas);
    ClearBackground(COL_BG_DEEP);
    BeginMode2D(ui_camera());
    atm_draw_static();
    if(app_shell())app_draw(); else screens_draw(game, &g_ui, NULL);
    draw_toast();
    atm_draw_vignette();
    TraceLog(LOG_INFO, "CAPTURE %s: atm draw calls=%d", path, atm_last_call_count());
    EndMode2D();
    EndTextureMode();

    export_canvas(path);
}

/* 生境样张：8 种大环境并排，用来核对"每个阶段站在什么地上"。
 * 只在 --shot 里出，不进游戏流程。 */
void ui_debug_capture_habitats(const char *path)
{
    static const char *k_range[HABITAT_COUNT] = {
        "阶段 0–1 · 原始生命 / 原核",
        "阶段 2–3 · 真核 / 多细胞",
        "阶段 4–5 · 组织分化 / 共生",
        "旁支 · 耐寒谱系",
        "阶段 6–7 · 认知圈 / 智慧生命",
        "阶段 8–9 · 技术圈 / 文明",
        "阶段 10 · 太空时代",
        "阶段 11 · 超越",
    };
    static const char *k_fauna[HABITAT_COUNT] = {
        "热泉光合席 · 嗜热古菌",
        "蓝细菌 · 藻类真核生物",
        "珊瑚尖塔 · 珊瑚共生体",
        "极地苔原 · 极端环境群落",
        "菌藻地衣 · 石松林",
        "礁石都市 · 轨道蜂群",
        "太空时代 · 星际方舟",
        "奇点 · 超越",
    };

    canvas_ensure(compute_ss());
    atm_ensure();

    BeginTextureMode(g_canvas);
    ClearBackground(COL_BG_DEEP);
    BeginMode2D(ui_camera());
    atm_draw_static();

    ui_text_strong("生境演替 · 大环境随时代更换", 40.0f, 24.0f, F_TITLE, COL_TEXT);
    ui_text("同一块展台，从热泉一路换到星云：阶段推进时环境整体替换，不再全程泡在海水里。",
            40.0f, 54.0f, F_CAPTION, COL_DIM);

    for (int i = 0; i < HABITAT_COUNT; ++i) {
        int col = i % 4, row = i / 4;
        Rectangle r = { 40.0f + (float)col * 300.0f, 86.0f + (float)row * 306.0f, 280.0f, 282.0f };
        ui_panel(r, R_CARD, COL_PANEL, Fade(COL_LINE, 0.55f));
        Rectangle art = { r.x + 8.0f, r.y + 8.0f, r.width - 16.0f, 190.0f };
        ui_clip_begin(art);
        habitat_draw(art, i, 6.0f, 0.9f);
        ui_clip_end();
        ui_panel(art, R_CARD - 4.0f, BLANK, Fade(COL_LINE, 0.35f));

        Color ac = habitat_accent(i);
        DrawCircleV((Vector2){ r.x + 18.0f, r.y + 212.0f }, 3.0f, ac);
        ui_text_strong(habitat_name(i), r.x + 28.0f, r.y + 204.0f, F_LABEL, COL_TEXT);
        ui_text(k_range[i], r.x + 14.0f, r.y + 230.0f, F_CAPTION, ac);
        ui_text(k_fauna[i], r.x + 14.0f, r.y + 252.0f, F_CAPTION, COL_DIM);
    }
    EndMode2D();
    EndTextureMode();

    export_canvas(path);
}

