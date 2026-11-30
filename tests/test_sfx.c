/*
 * test_sfx.c —— 交互音效的机器验收
 *
 * 为什么需要这个测试：音效是唯一"编译器管不着、人耳才能判断"的资产。
 * 一个 wav 可以是格式合法但完全静音、首样本从满幅突起（每次播放都"啪"一声）、
 * 或者归一化时被截到 ±32767（听起来像破喇叭）。这些都不是崩溃，也不会有人
 * 报 bug——只会让玩家觉得"这游戏音效很廉价"。
 *
 * 所以这里用机器能判的五条：格式一致、时长合理、不是静音、没有削波、
 * 首尾落在静区。人耳只负责最后一步"好不好听"。
 *
 * 同时用 raylib 的 LoadWave 走一遍真实加载路径——如果哪天 wav 被换成
 * raylib 不认的编码（比如 24bit 或多声道），这里会先炸，而不是玩家的喇叭。
 *
 * 新增音效时：把名字加进 k_items[]，与 src/ui.c 的 k_sfx[] 保持一致。
 */
#include "raylib.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *name;
    double min_dur;
    double max_dur;
} SfxItem;

static const SfxItem k_items[] = {
    { "click",     0.03, 0.20 },   /* 初版三个：手感已定，只校验没被改坏 */
    { "buy",       0.10, 0.40 },
    { "evolve",    0.30, 0.80 },
    { "hover",     0.02, 0.12 },   /* 极短，靠 2.2kHz 抢耳朵 */
    { "tab",       0.04, 0.15 },
    { "open",      0.12, 0.40 },
    { "close",     0.10, 0.35 },
    { "deny",      0.10, 0.35 },
    { "achieve",   0.45, 1.10 },   /* 琶音，尾巴要留够 */
    { "crisis",    0.30, 0.90 },
    { "era",       0.80, 2.20 },   /* 钟声，长衰减 */
    { "reward",    0.15, 0.50 },
    { "speciate",  0.25, 0.80 },
    { "mutate",    0.15, 0.50 },
};

#define ITEM_COUNT ((int)(sizeof(k_items) / sizeof(k_items[0])))
#define SFX_DIR "assets/sfx/"

/* 读原始 PCM 做波形体检。不用 raylib 的 Wave.data：不同版本对 data 的
 * 内部表示（float / short）不一致，而这里要判的恰好是原始 16bit 幅度。 */
static int scan_pcm(const char *path, int *peak_out, int *first_out, int *last_out,
                    int *clip_out, int *n_out)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 0;

    unsigned char hdr[44];
    if (fread(hdr, 1, sizeof hdr, f) != sizeof hdr) { fclose(f); return 0; }
    if (memcmp(hdr, "RIFF", 4) != 0 || memcmp(hdr + 8, "WAVE", 4) != 0) {
        fclose(f);
        return 0;
    }

    int peak = 0, first = 0, last = 0, clip = 0, n = 0;
    short s;
    while (fread(&s, sizeof s, 1, f) == 1) {
        int v = s;
        if (v < 0) v = -v;
        if (n == 0) first = v;
        if (v > peak) peak = v;
        if (s >= 32767 || s <= -32767) ++clip;
        last = v;
        ++n;
    }
    fclose(f);

    *peak_out = peak; *first_out = first; *last_out = last;
    *clip_out = clip; *n_out = n;
    return n > 0;
}

int main(void)
{
    int fail = 0, total = 0;

    printf("音效验收：%d 个\n", ITEM_COUNT);
    for (int i = 0; i < ITEM_COUNT; ++i) {
        const SfxItem *it = &k_items[i];
        char path[256];
        snprintf(path, sizeof path, "%s%s.wav", SFX_DIR, it->name);
        ++total;

        /* ① raylib 能不能把它当 Wave 读进来 */
        Wave w = LoadWave(path);
        if (!IsWaveValid(w)) {
            printf("  FAIL %-9s raylib 无法加载（文件缺失或编码不支持）\n", it->name);
            ++fail;
            continue;
        }
        double dur = (double)w.frameCount / (double)w.sampleRate;
        int bad_fmt = (w.sampleRate != 22050) || (w.channels != 1) || (w.sampleSize != 16);
        UnloadWave(w);

        if (bad_fmt) {
            printf("  FAIL %-9s 格式应为 22050Hz/单声道/16bit\n", it->name);
            ++fail;
            continue;
        }
        if (dur < it->min_dur || dur > it->max_dur) {
            printf("  FAIL %-9s 时长 %.2fs 不在 [%.2f, %.2f]\n",
                   it->name, dur, it->min_dur, it->max_dur);
            ++fail;
            continue;
        }

        /* ② 波形体检 */
        int peak = 0, first = 0, last = 0, clip = 0, n = 0;
        if (!scan_pcm(path, &peak, &first, &last, &clip, &n)) {
            printf("  FAIL %-9s PCM 扫描失败\n", it->name);
            ++fail;
            continue;
        }
        if (peak < 800) {                       /* ~2.4% 满幅：低于这基本是静音 */
            printf("  FAIL %-9s 峰值 %d 过低，接近静音\n", it->name, peak);
            ++fail;
            continue;
        }
        if (clip > n / 200 || peak >= 32767) {  /* 超过 0.5% 样本被截断 = 归一化削顶 */
            printf("  FAIL %-9s 削波（peak=%d, clip=%d/%d）\n", it->name, peak, clip, n);
            ++fail;
            continue;
        }
        /* ③ 首尾必须落在静区：合成时做了 2–4ms 淡入淡出，掉了这一步每播一次就"啪"。
         * 阈值 200（约 0.6% 满幅）是照着实际故障定的：初版三个音效未收尾时
         * 尾样本是 348/183/77，600 的阈值会把 348 放过去，等于没守。 */
        if (first > 200 || last > 200) {
            printf("  FAIL %-9s 起止未淡入淡出（first=%d last=%d）\n",
                   it->name, first, last);
            ++fail;
            continue;
        }

        printf("  ok   %-9s %.2fs  peak=%5d  fade=%d/%d\n",
               it->name, dur, peak, first, last);
    }

    printf("\n音效：%d 个，%d 个失败\n", total, fail);
    return fail == 0 ? 0 : 1;
}
