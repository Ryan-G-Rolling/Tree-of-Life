/*
 * test_sfx.c —— 交互音效与背景音乐的机器验收
 *
 * 为什么需要这个测试：音频是唯一"编译器管不着、人耳才能判断"的资产。
 * 一个 wav 可以是格式合法但完全静音、首样本从满幅突起（每次播放都"啪"一声）、
 * 或者归一化时被截到 ±32767（听起来像破喇叭）。这些都不是崩溃，也不会有人
 * 报 bug——只会让玩家觉得"这游戏音效很廉价"。
 *
 * 所以这里用机器能判的几条：格式一致、时长合理、不是静音、没有削波、
 * 端点行为正确。人耳只负责最后一步"好不好听"。
 *
 * 端点行为分两种，这是本文件最容易搞错的地方：
 *   · 一次性音效（loop=0）：首尾都必须落在静区。合成时做了 2–4ms 淡入淡出，
 *     掉了这一步，播放开始 / 结束时从 0 阶跃到非零，扬声器就"啪"一下。
 *   · 循环音乐（loop=1）：首尾都必须**相等**（接缝连续），绝不能淡出 ——
 *     淡出会在每次循环时留一段音量凹陷，比咔哒还难听。
 *     判据取"接缝跳变不超过接缝附近的局部最大样本差"：那正是波形自己
 *     一个采样间隔的正常变化量，跳变不超过它，就听不出接缝。
 *
 * 同时用 raylib 的 LoadWave 走一遍真实加载路径——如果哪天 wav 被换成
 * raylib 不认的编码（比如 24bit 或多声道），这里会先炸，而不是玩家的喇叭。
 *
 * 新增素材时：往 k_items[] 里加一行，与 src/ui.c 的 k_sfx[] 保持一致。
 */
#include "raylib.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *path;       /* assets/sfx/xxx.wav 或 assets/bgm/xxx.wav */
    double min_dur;
    double max_dur;
    int loop;               /* 1 = 循环素材，判接缝连续而不是首尾静区 */
} SfxItem;

static const SfxItem k_items[] = {
    { "assets/sfx/click.wav",     0.03, 0.20, 0 },  /* 初版三个：手感已定，只校验没被改坏 */
    { "assets/sfx/buy.wav",       0.10, 0.40, 0 },
    { "assets/sfx/evolve.wav",    0.30, 0.80, 0 },
    { "assets/sfx/hover.wav",     0.02, 0.12, 0 },  /* 极短，靠 2.2kHz 抢耳朵 */
    { "assets/sfx/tab.wav",       0.04, 0.15, 0 },
    { "assets/sfx/open.wav",      0.12, 0.40, 0 },
    { "assets/sfx/close.wav",     0.10, 0.35, 0 },
    { "assets/sfx/deny.wav",      0.10, 0.35, 0 },
    { "assets/sfx/achieve.wav",   0.45, 1.10, 0 },  /* 琶音，尾巴要留够 */
    /* 危机是三段式（撕口 0.14 → 吸气 → 撞击 0.12–0.64 → 余韵到 1.34），
     * 比旧版的 0.50s 长一倍多。旧版 55→38Hz 在笔记本喇叭上根本不出声。 */
    { "assets/sfx/crisis.wav",    1.00, 1.60, 0 },
    /* 新阶段是四层（升空 0.74 + 三音钟 0.56 起 + 闪光到 1.30 + 地基），
     * 从旧的 1.4s 单记钟扩到 2.2s。下限卡 1.90 —— 掉一层就会短于这个数。 */
    { "assets/sfx/era.wav",       1.90, 2.60, 0 },
    { "assets/sfx/reward.wav",    0.15, 0.50, 0 },
    { "assets/sfx/speciate.wav",  0.70, 1.30, 0 },  /* 琶音 + 气声 + 双气泡 + 尾钟 */
    { "assets/sfx/mutate.wav",    0.15, 0.50, 0 },
    /* 背景音乐：32 秒整数循环。时长卡得很紧 —— 一旦不是整数秒，
     * 所有整数 Hz 的振荡器在接缝处就不再回零，循环会咔哒一声。 */
    { "assets/bgm/main.wav",     31.90, 32.10, 1 },
};

#define ITEM_COUNT ((int)(sizeof(k_items) / sizeof(k_items[0])))

/* 接缝局部窗口：50ms @ 22050Hz。格式断言已经钉死 22050，这里可以直接算。 */
#define SEAM_WIN 1102

/* 读原始 PCM 做波形体检。不用 raylib 的 Wave.data：不同版本对 data 的
 * 内部表示（float / short）不一致，而这里要判的恰好是原始 16bit 幅度。
 *
 * hmax/tmax 是首尾各 50ms 内的最大相邻样本差，循环素材拿它当接缝判据的上限。 */
static int scan_pcm(const char *path, int *peak_out, int *first_out, int *last_out,
                    int *clip_out, int *n_out, int *hmax_out, int *tmax_out)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 0;

    unsigned char hdr[44];
    if (fread(hdr, 1, sizeof hdr, f) != sizeof hdr) { fclose(f); return 0; }
    if (memcmp(hdr, "RIFF", 4) != 0 || memcmp(hdr + 8, "WAVE", 4) != 0) {
        fclose(f);
        return 0;
    }

    /* 全部读进来再算：最大的 BGM 也就 1.4MB，比流式统计省事得多，
     * 也让"首尾 50ms 的最大差分"这种需要双向看的指标写起来直白。 */
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return 0; }
    long sz = ftell(f);
    if (sz <= 44) { fclose(f); return 0; }
    int cnt = (int)((sz - 44) / 2);
    short *buf = (short *)malloc((size_t)cnt * sizeof(short));
    if (!buf) { fclose(f); return 0; }
    fseek(f, 44, SEEK_SET);
    if ((int)fread(buf, sizeof(short), (size_t)cnt, f) != cnt) {
        free(buf); fclose(f); return 0;
    }
    fclose(f);

    int peak = 0, clip = 0;
    for (int i = 0; i < cnt; ++i) {
        int v = buf[i];
        if (v < 0) v = -v;
        if (v > peak) peak = v;
        if (buf[i] >= 32767 || buf[i] <= -32767) ++clip;
    }

    int win = SEAM_WIN;
    if (win > cnt) win = cnt;
    int hmax = 0, tmax = 0;
    for (int i = 1; i < win; ++i) {
        int d = abs((int)buf[i] - (int)buf[i - 1]);
        if (d > hmax) hmax = d;
    }
    for (int i = cnt - win + 1; i < cnt; ++i) {
        int d = abs((int)buf[i] - (int)buf[i - 1]);
        if (d > tmax) tmax = d;
    }

    *peak_out = peak;
    *first_out = abs((int)buf[0]);
    *last_out = abs((int)buf[cnt - 1]);
    *clip_out = clip;
    *n_out = cnt;
    *hmax_out = hmax;
    *tmax_out = tmax;

    /* 接缝差单独用原值算，不能拿绝对值相减（一正一负会算成 0）。 */
    free(buf);
    return 1;
}

/* 接缝跳变要原始符号，所以再读一次首尾两个样本。
 * 单独开一个函数而不是让 scan_pcm 多吐两个参数，是因为只有循环素材要它。 */
static int seam_jump(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return -1; }
    long sz = ftell(f);
    if (sz <= 46) { fclose(f); return -1; }
    int cnt = (int)((sz - 44) / 2);

    short a = 0, b = 0;
    fseek(f, 44, SEEK_SET);
    if (fread(&a, sizeof a, 1, f) != 1) { fclose(f); return -1; }
    fseek(f, 44 + (long)(cnt - 1) * 2, SEEK_SET);
    if (fread(&b, sizeof b, 1, f) != 1) { fclose(f); return -1; }
    fclose(f);
    return abs((int)a - (int)b);
}

/* 循环音乐不能有"整段塌成静音"的地方：按 0.5 秒窗口算 RMS，取最小值。
 * 返回值是千分比（1/1000 满幅），0 表示完全静音。 */
static int min_window_rms(const char *path, int win_samples)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return -1; }
    long sz = ftell(f);
    if (sz <= 44) { fclose(f); return -1; }
    int cnt = (int)((sz - 44) / 2);
    short *buf = (short *)malloc((size_t)cnt * sizeof(short));
    if (!buf) { fclose(f); return -1; }
    fseek(f, 44, SEEK_SET);
    if ((int)fread(buf, sizeof(short), (size_t)cnt, f) != cnt) {
        free(buf); fclose(f); return -1;
    }
    fclose(f);

    int best = 1000000;
    for (int s = 0; s + win_samples <= cnt; s += win_samples) {
        double acc = 0.0;
        for (int i = 0; i < win_samples; ++i) {
            double v = buf[s + i] / 32767.0;
            acc += v * v;
        }
        int rms = (int)(sqrt(acc / win_samples) * 1000.0);
        if (rms < best) best = rms;
    }
    free(buf);
    return (best == 1000000) ? 0 : best;
}

int main(void)
{
    int fail = 0, total = 0;

    printf("音频验收：%d 个\n", ITEM_COUNT);
    for (int i = 0; i < ITEM_COUNT; ++i) {
        const SfxItem *it = &k_items[i];
        const char *name = strrchr(it->path, '/');
        name = name ? name + 1 : it->path;
        ++total;

        /* ① raylib 能不能把它当 Wave 读进来 */
        Wave w = LoadWave(it->path);
        if (!IsWaveValid(w)) {
            printf("  FAIL %-12s raylib 无法加载（文件缺失或编码不支持）\n", name);
            ++fail;
            continue;
        }
        double dur = (double)w.frameCount / (double)w.sampleRate;
        int bad_fmt = (w.sampleRate != 22050) || (w.channels != 1) || (w.sampleSize != 16);
        UnloadWave(w);

        if (bad_fmt) {
            printf("  FAIL %-12s 格式应为 22050Hz/单声道/16bit\n", name);
            ++fail;
            continue;
        }
        if (dur < it->min_dur || dur > it->max_dur) {
            printf("  FAIL %-12s 时长 %.2fs 不在 [%.2f, %.2f]\n",
                   name, dur, it->min_dur, it->max_dur);
            ++fail;
            continue;
        }

        /* ② 波形体检 */
        int peak = 0, first = 0, last = 0, clip = 0, n = 0, hmax = 0, tmax = 0;
        if (!scan_pcm(it->path, &peak, &first, &last, &clip, &n, &hmax, &tmax)) {
            printf("  FAIL %-12s PCM 扫描失败\n", name);
            ++fail;
            continue;
        }
        if (peak < 800) {                       /* ~2.4% 满幅：低于这基本是静音 */
            printf("  FAIL %-12s 峰值 %d 过低，接近静音\n", name, peak);
            ++fail;
            continue;
        }
        if (clip > n / 200 || peak >= 32767) {  /* 超过 0.5% 样本被截断 = 归一化削顶 */
            printf("  FAIL %-12s 削波（peak=%d, clip=%d/%d）\n", name, peak, clip, n);
            ++fail;
            continue;
        }

        /* ③ 端点行为：一次性音效判"首尾在静区"，循环音乐判"接缝连续" */
        if (it->loop) {
            int seam = seam_jump(it->path);
            int allow = (hmax > tmax) ? hmax : tmax;
            int rms = min_window_rms(it->path, 11025);   /* 0.5 秒 */
            if (seam < 0) {
                printf("  FAIL %-12s 接缝读取失败\n", name);
                ++fail;
                continue;
            }
            if (seam > allow) {
                printf("  FAIL %-12s 接缝跳变 %d 超过局部最大差分 %d（循环会咔哒）\n",
                       name, seam, allow);
                ++fail;
                continue;
            }
            if (rms < 40) {                  /* 4% 满幅：低于这听得出"音乐断了" */
                printf("  FAIL %-12s 有段落 RMS 仅 %d/1000，接近静音\n", name, rms);
                ++fail;
                continue;
            }
            printf("  ok   %-12s %.2fs  peak=%5d  接缝=%4d/%4d  最小RMS=%d/1000\n",
                   name, dur, peak, seam, allow, rms);
            continue;
        }

        /* 阈值 200（约 0.6% 满幅）是照着实际故障定的：初版三个音效未收尾时
         * 尾样本是 348/183/77，600 的阈值会把 348 放过去，等于没守。 */
        if (first > 200 || last > 200) {
            printf("  FAIL %-12s 起止未淡入淡出（first=%d last=%d）\n",
                   name, first, last);
            ++fail;
            continue;
        }

        printf("  ok   %-12s %.2fs  peak=%5d  fade=%d/%d\n",
               name, dur, peak, first, last);
    }

    printf("\n音频：%d 个，%d 个失败\n", total, fail);
    return fail == 0 ? 0 : 1;
}
