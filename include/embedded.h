#ifndef EMBEDDED_H
#define EMBEDDED_H

#include <stdbool.h>

/*
 * embedded.h  ——  资源内嵌层
 *
 * 单文件发布版（make dist）用 objcopy 把 assets/ 里的字体、纹理、音效
 * 编成目标文件链进 exe，运行时直接从内存读，不需要旁边的 assets/ 目录。
 *
 * 普通构建没有定义 EMBED_ASSETS，也没有那些符号：emb_get() 一律返回 false，
 * 调用处自动退回原来的文件路径 —— 开发期的热替换（改图 / 换字体）照旧有效。
 */

typedef enum {
    EMB_FONT = 0,     /* assets/fonts/ui_zh.ttf */
    EMB_NEBULA,       /* assets/tex/nebula.png   */
    EMB_SPECIMEN,     /* assets/tex/specimen.png */
    EMB_CLICK,        /* assets/sfx/click.wav   培养皿采集 */
    EMB_BUY,          /* assets/sfx/buy.wav     购买 / 消费 */
    EMB_EVOLVE,       /* assets/sfx/evolve.wav  进化 / 分化 / 纪元 */
    /* v29 交互音效族：按"发生了什么"分工，而不是所有点击共用 buy。
     * 新增顺序必须与 src/embedded.c 的 k_start/k_end 数组严格一致 ——
     * 那里是按位置索引的，错一格就会把 hover 播成危机。 */
    EMB_HOVER,        /* assets/sfx/hover.wav    悬停（极轻，带节流） */
    EMB_TAB,          /* assets/sfx/tab.wav      页签 / 视图切换 / 翻页 */
    EMB_OPEN,         /* assets/sfx/open.wav     打开弹层（上行） */
    EMB_CLOSE,        /* assets/sfx/close.wav    关闭弹层（下行） */
    EMB_DENY,         /* assets/sfx/deny.wav     条件不足 / 不可用 */
    EMB_ACHIEVE,      /* assets/sfx/achieve.wav  成就解锁 */
    EMB_CRISIS,       /* assets/sfx/crisis.wav   危机降临 */
    EMB_ERA,          /* assets/sfx/era.wav      纪元推进 / 结算 */
    EMB_REWARD,       /* assets/sfx/reward.wav   领取奖励 / 增益 */
    EMB_SPECIATE,     /* assets/sfx/speciate.wav 分化出新物种 */
    EMB_MUTATE,       /* assets/sfx/mutate.wav   选择突变 */
    /* 背景音乐：和音效不是一类东西 —— 它是循环流（raylib Music），
     * 加载方式、播放接口、音量语义都不同，所以单独一个 id。 */
    EMB_BGM,          /* assets/bgm/main.wav     32 秒无缝循环 */
    /* 19 张形态族插画，顺序必须与 tex.h 的 TexMorph 一致；
     * 用 emb_morph_id() 把形态族号换算成资源 id。 */
    EMB_TEXM_FIRST,
    EMB_TEXM_LAST = EMB_TEXM_FIRST + 18,
    EMB_COUNT
} EmbId;

#define EMB_MORPH_COUNT 19
#define emb_morph_id(morph) ((EmbId)(EMB_TEXM_FIRST + (int)(morph)))

/* 取内嵌资源。取到则 *data 指向只读数据、*size 是字节数，返回 true。
 * 编译时没内嵌（普通构建）就返回 false。 */
bool emb_get(EmbId id, const unsigned char **data, int *size);

/* 是否有任何内嵌资源（启动日志用：区分"单文件版"与"读目录版"）。 */
bool emb_any(void);

#endif /* EMBEDDED_H */
