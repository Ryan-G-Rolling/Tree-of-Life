#!/usr/bin/env python3
"""生成游戏内全部音效（纯合成，无外部素材、无版权问题）。

用法：
    python tools/gen_sfx.py            # 写 assets/sfx/*.wav
    python tools/gen_sfx.py --check    # 只打印时长/峰值，不写文件

输出：22.05kHz 单声道 16bit WAV。

为什么不从素材库找现成 wav：
  ① 单文件 exe 要求音效能被 objcopy 编进 exe，裸 wav 越小越好；
  ② 授权来源难交代 —— 合成波形是纯数学产物，没有第三方权利；
  ③ 参数必须可调：想让危机更闷，改一个 Hz 数重跑即可。

分层设计（听感层面）：
  · click / buy / evolve 三个是初版就有的，**生成代码一字未动**，
    玩家已经熟悉这三个音的手感，重做只会让"老玩家"觉得不对劲；
  · 新增 11 个按交互语义分组，同族共用音色基因（扫频方向、泛音结构、
    噪声带宽），玩家不用看画面也能分辨"这是打开 / 这是关闭 / 这是拒绝"；
  · 峰值控制在 0.16–0.62，UI 音效是背景，不该盖过玩家的思考；
  · 首尾各留 2–4ms 淡入淡出，杜绝爆音 —— 这是合成音效最常见的低级瑕疵。

确定性：random 固定种子，同样的参数每次生成字节一致。否则每跑一次
make dist 就换一批 wav，仓库里全是无意义的二进制 diff。
"""
import math
import os
import random
import struct
import sys
import time
import wave

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "assets", "sfx")
BGM_OUT = os.path.join(ROOT, "assets", "bgm")
RATE = 22050
SEED = 20261130


# ---------------------------------------------------------------- 初版工具（勿改）

def write_wav(path, samples):
    with wave.open(path, "wb") as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(RATE)
        frames = b"".join(struct.pack("<h", max(-32767, min(32767, int(s * 32767)))) for s in samples)
        f.writeframes(frames)


def tone(freq, dur, amp=0.35, decay=18.0, harmonics=(1.0, 0.35, 0.15)):
    n = int(RATE * dur)
    out = []
    for i in range(n):
        t = i / RATE
        env = math.exp(-decay * t)
        s = 0.0
        for k, h in enumerate(harmonics, start=1):
            s += h * math.sin(2 * math.pi * freq * k * t)
        out.append(s * amp * env / sum(harmonics))
    return out


def mix(a, b, offset):
    n = max(len(a), offset + len(b))
    out = [0.0] * n
    for i, v in enumerate(a):
        out[i] += v
    for i, v in enumerate(b):
        out[offset + i] += v
    return out


# ---------------------------------------------------------------- 新音效工具

def n_of(seconds):
    """秒 → 样本数（至少 1，避免 0 长度数组）。"""
    return max(1, int(round(seconds * RATE)))


def sine(freq, seconds, phase=0.0):
    n = n_of(seconds)
    w = 2.0 * math.pi * freq / RATE
    return [math.sin(w * i + phase) for i in range(n)]


def chirp(f0, f1, seconds, expo=True):
    """扫频。必须做相位累积 —— 直接写 sin(2π f(t)·t) 会让瞬时频率翻倍。

    expo=True 走指数插值，听感上是"均匀"的滑音；线性插值在跨越两个八度时
    会觉得前半段拖、后半段突然快。
    """
    n = n_of(seconds)
    out = [0.0] * n
    ph = 0.0
    for i in range(n):
        u = i / max(1, n - 1)
        f = f0 * (f1 / f0) ** u if expo else f0 + (f1 - f0) * u
        ph += 2.0 * math.pi * f / RATE
        out[i] = math.sin(ph)
    return out


def white(n, rng):
    return [rng.uniform(-1.0, 1.0) for _ in range(n)]


def lowpass(buf, cutoff_hz, order=1):
    """一阶低通（可串联多阶）。把白噪声磨成气声 / 纸声 / 闷响。"""
    a = 1.0 - math.exp(-2.0 * math.pi * cutoff_hz / RATE)
    out = list(buf)
    for _ in range(order):
        y = 0.0
        for i, x in enumerate(out):
            y += a * (x - y)
            out[i] = y
    return out


def highpass(buf, cutoff_hz):
    a = 1.0 - math.exp(-2.0 * math.pi * cutoff_hz / RATE)
    y = 0.0
    out = list(buf)
    for i, x in enumerate(buf):
        y += a * (x - y)
        out[i] = x - y
    return out


def bandpass(buf, lo, hi):
    return highpass(lowpass(buf, hi, 2), lo)


def soft_clip(buf, drive=1.0):
    """tanh 软削波：给低频加奇次谐波，听起来"厚 / 有压迫感"。
    超过 1.0 会被 tanh 压回来，所以它同时也是一个安全阀。"""
    k = math.tanh(drive)
    return [math.tanh(drive * x) / k for x in buf]


def tau_env(n, attack=0.004, tau=0.12):
    """指数衰减包络：前 attack 秒线性淡入，之后 e^(-t/tau)。

    attack 不能为 0 —— 直接从 0 跳到峰值会有一声"哒"，爆音。
    """
    a = max(1, int(attack * RATE))
    out = [0.0] * n
    for i in range(n):
        t = i / RATE
        e = i / a if i < a else math.exp(-(t - attack) / max(1e-4, tau))
        out[i] = e
    return out


def reverb(buf, delay_s=0.055, decay=0.30, taps=3):
    """极简反馈延迟，给钟声 / 琶音一点空间感。
    不做卷积混响 —— 那是几百行代码换一点点提升，UI 音效不需要。"""
    n = len(buf)
    d = n_of(delay_s)
    out = list(buf)
    for t in range(1, taps + 1):
        off = d * t
        g = decay ** t
        for i in range(n):
            if i - off >= 0:
                out[i] += buf[i - off] * g
    return out


def stack(*layers):
    """等长对齐后相加；短的自然截断。"""
    n = max(len(x) for x in layers) if layers else 0
    out = [0.0] * n
    for layer in layers:
        for i, v in enumerate(layer):
            out[i] += v
    return out


def gain(buf, g):
    return [x * g for x in buf]


def apply_env(buf, env):
    return [x * env[i] if i < len(env) else 0.0 for i, x in enumerate(buf)]


def place(dst, src, at_s):
    """把 src 叠加到 dst 的 at_s 秒处（琶音 / 多段脉冲用）。"""
    off = n_of(at_s)
    need = off + len(src)
    while len(dst) < need:
        dst.append(0.0)
    for i, v in enumerate(src):
        dst[off + i] += v
    return dst


def finish(buf, peak, fin=0.002, fout=0.004):
    """归一化到目标峰值，再首尾淡入淡出。"""
    m = max(abs(x) for x in buf) if buf else 0.0
    if m > 1e-9:
        buf = [x * (peak / m) for x in buf]
    n = len(buf)
    a = max(1, int(fin * RATE))
    b = max(1, int(fout * RATE))
    out = list(buf)
    for i in range(min(a, n)):
        out[i] *= i / a
    for i in range(min(b, n)):
        out[n - 1 - i] *= i / b
    return out


def tail_taper(buf, seconds):
    """把结尾 seconds 秒按升余弦收到 0。

    为什么长音必须单独收尾：`finish()` 只做 4ms 淡出，而一记两秒的钟在
    两秒处通常还剩 5–10% 的余量 —— 4ms 内从 8% 削到 0，就是一声轻"哒"。
    这里用 0.25–0.5 秒慢慢收，听感上是"余音自然散尽"，同时也是
    test-sfx 里"首尾落在静区"那条断言能成立的物理前提（阈值 200/32767）。
    """
    n = min(len(buf), n_of(seconds))
    for i in range(n):
        k = 0.5 * (1.0 + math.cos(math.pi * i / n))   # i=0 时为 1，末尾为 0
        buf[len(buf) - n + i] *= k
    return buf


def fade_out(buf, sec=0.003):
    """只做尾部收尾。初版三个音效是直接截断的（末尾样本 348/183/77），
    播放结束时从非零值阶跃到 0，扬声器会"哒"一下。波形主体不动，
    只把最后 3ms 拉成线性斜坡 —— 听感上没有区别，但去掉了这个尾巴。"""
    n = len(buf)
    b = max(1, int(sec * RATE))
    out = list(buf)
    for i in range(min(b, n)):
        out[n - 1 - i] *= i / b
    return out


# ---------------------------------------------------------------- 新增音效

def sfx_hover(rng):
    """悬停：2.2kHz 一声轻"滴"，50ms，比一次眨眼还短。

    为什么不用更低的频率：低频短音在小喇叭上听不清，反而像电流杂音；
    2kHz 附近是人耳最敏感的区间，极短极轻也能被感知。
    """
    body = stack(sine(2200.0, 0.05), gain(sine(4400.0, 0.05), 0.22))
    return ("hover", apply_env(body, tau_env(n_of(0.05), attack=0.0015, tau=0.012)),
            0.16, "悬停按钮：2.2kHz 极短滴声")


def sfx_tab(rng):
    """页签 / 视图切换：一张薄纸翻过去，70ms。

    噪声经 2.5–7kHz 带通 = 纸的"沙"；垫一个 180Hz 短点击 = 手感有落点。
    """
    n = n_of(0.07)
    paper = apply_env(bandpass(white(n, rng), 2500.0, 7000.0),
                      tau_env(n, attack=0.001, tau=0.016))
    thump = apply_env(sine(180.0, 0.07), tau_env(n_of(0.07), attack=0.001, tau=0.020))
    return ("tab", stack(paper, gain(thump, 0.55)), 0.30, "页签切换：带通噪声 + 低频落点")


def sfx_open(rng):
    """打开弹层：240→720Hz 上行扫频 + 一层气声，220ms。

    上行 = "展开 / 进入"，和界面里向上滑入的动画同向。
    """
    n = n_of(0.22)
    body = apply_env(stack(chirp(240.0, 720.0, 0.22), gain(chirp(120.0, 360.0, 0.22), 0.30)),
                     tau_env(n, attack=0.012, tau=0.11))
    air = apply_env(gain(lowpass(white(n, rng), 1800.0, 2), 0.18),
                    tau_env(n, attack=0.030, tau=0.09))
    return ("open", stack(body, air), 0.34, "打开弹层：上行扫频 + 气声")


def sfx_close(rng):
    """关闭弹层：720→200Hz 下行，比 open 更短更闷，170ms。

    和 open 共用扫频基因、方向相反 —— 玩家听两次就能把两者对上号，
    不需要任何文字提示。
    """
    n = n_of(0.17)
    body = apply_env(lowpass(chirp(720.0, 200.0, 0.17), 1400.0, 1),
                     tau_env(n, attack=0.008, tau=0.070))
    thump = apply_env(sine(150.0, 0.17), tau_env(n, attack=0.004, tau=0.045))
    return ("close", stack(body, gain(thump, 0.35)), 0.32, "关闭弹层：下行扫频，更闷更短")


def sfx_deny(rng):
    """不可用 / 条件不足：两声闷哼，第二声略低，170ms。

    为什么是"两声"：单声太像普通点击，玩家分不出自己被拒绝了。
    两声短促下行（150→132Hz）在游戏里几乎约定俗成地表示"不行"。
    """
    one = apply_env(stack(sine(150.0, 0.07), gain(sine(300.0, 0.07), 0.25)),
                    tau_env(n_of(0.07), attack=0.002, tau=0.028))
    two = apply_env(stack(sine(132.0, 0.09), gain(sine(264.0, 0.09), 0.22)),
                    tau_env(n_of(0.09), attack=0.002, tau=0.034))
    return ("deny", soft_clip(place(place([], one, 0.0), two, 0.085), 1.4),
            0.40, "拒绝：两声下行的闷哼")


def sfx_achieve(rng):
    """成就解锁：E5–G5–B5 三音琶音，700ms。

    大三和弦根音上行听起来"完成、褒奖"。每个音叠 2 次谐波（0.28）和
    3 次谐波（0.10）—— 只有纯正弦会像测试音，加泛音才有"铃"的质感。
    """
    buf = []
    for i, f in enumerate((659.26, 783.99, 987.77)):
        voice = stack(sine(f, 0.55), gain(sine(f * 2.0, 0.55), 0.28),
                      gain(sine(f * 3.0, 0.55), 0.10))
        voice = apply_env(voice, tau_env(n_of(0.55), attack=0.006, tau=0.170))
        place(buf, voice, i * 0.085)
    return ("achieve", reverb(buf, 0.058, 0.30, 3), 0.42, "成就解锁：大三和弦上行琶音")


def sfx_crisis(rng):
    """危机降临：三段式，1.35s（旧版 0.50s 的两个问题见下）。

    旧版是 55→38Hz 下扫 + 一阵噪声。听起来"像被掐了一下"，不像危机：
      ① 终点 38Hz 在笔记本 / 手机喇叭上几乎不出声（那些喇叭 100Hz 以下
         就不响应了），危机在最常见的设备上等于没响；
      ② 单向下扫在听感上表达的是"结束了"，而危机是"开始了"；
      ③ 没有不协和 —— 而"不安"在听觉上是靠音程关系制造的，不是靠响度。

    新结构按电影音效的经典顺序（撕口 → 吸气 → 撞击 → 余韵）：
      0.00  高频撕口   2.5–8kHz 带通噪声，0.8ms 起音、32ms 衰减。
                       先在耳膜上"划一刀"，把注意力从当前操作里拽出来。
      0.02  上行吸气   300→1000Hz 滑音 + 钟形包络。撞击前的 0.2 秒空档，
                       这是让"撞击"听起来有重量的关键 —— 没有吸气的撞击只是噪音。
      0.12  撞击       130→42Hz 指数下扫 + tanh(3.2)。起点抬到 130 而不是旧版的
                       55：小喇叭要先听见"砰"，再感觉到"沉"。tanh 磨出的奇次谐波
                       让低频在小喇叭上也有存在感（纯正弦会直接消失）。
      0.34  不协和余韵 82 与 87Hz 相差 5Hz，产生 5 次/秒的拍频；再叠一个 116Hz
                       的三全音（增四度）。拍频 + 增四度是"不安"的物理来源，
                       比任何旋律都直接 —— 人耳对 5Hz 的幅度起伏天生警觉。
                       整体再乘 8Hz 颤音，像电流不稳、像什么东西在抽搐。
      全程  次低频     40Hz rumble，小喇叭听不见，戴耳机会感到"地面在低鸣"。
    """
    total = n_of(1.35)

    # ① 撕口：一阶高通 + 一颗下行哨音。
    #    为什么不做低通：Nyquist 本身就是上限，再套一个 8kHz 低通只会把能量
    #    再削一半，而白噪声的感知响度取决于 RMS 不是峰值 —— 上一版就是在这里
    #    输给低频的（实测高频段只占 2% 能量，撕口等于没响）。
    #    soft_clip 把噪声的尖峰压下来、保住 RMS，免得它在最后的峰值归一化里
    #    把整段音量吃掉。哨音（3k→1.3k）频谱集中，是"撕裂感"的主干。
    rip_n = n_of(0.22)
    rip = soft_clip(gain(highpass(white(rip_n, rng), 2800.0), 1.40), 1.2)
    rip = stack(rip, gain(chirp(3000.0, 1300.0, 0.22), 0.30))
    rip = apply_env(gain(rip, 0.55), tau_env(rip_n, attack=0.0008, tau=0.055))

    # ② 吸气：撞击前的空档，钟形包络（峰值在 3/4 处，末尾快速收）
    sw_n = n_of(0.20)
    swell = chirp(300.0, 1000.0, 0.20)
    shape = [(i / sw_n) ** 1.5 * (1.0 - i / sw_n) ** 0.30 for i in range(sw_n)]
    m = max(shape) or 1.0
    swell = apply_env(gain(swell, 0.22), [e / m for e in shape])

    # ③ 撞击：基频 130→42Hz，再叠一个八度关系的中频层（260→95Hz）。
    #    只留次低频的话，小喇叭上只剩"噗"的一声闷响，没有"砰"的实体感。
    imp_n = n_of(0.52)
    impact = soft_clip(chirp(130.0, 42.0, 0.52), 3.2)
    impact = stack(impact, gain(chirp(260.0, 95.0, 0.52), 0.35))
    impact = apply_env(gain(impact, 0.85), tau_env(imp_n, attack=0.004, tau=0.200))

    # ④ 不协和余韵：搬到中频，因为拍频必须"被听见"才起作用。
    #    上一版用的是 82/87Hz —— 5Hz 拍频确实做出来了，但那两个音在笔记本
    #    喇叭上几乎不出声，等于白做。330 与 337 相差 7Hz 落在中频，7 次/秒的
    #    起伏是能明确感知的"抖"；466 是 330 的三全音，最不协和的音程；
    #    82Hz 留作底，戴耳机的人会感到它在胸口。
    dis_n = n_of(1.00)
    diss = stack(sine(330.0, 1.00),
                 gain(sine(337.0, 1.00), 0.90),
                 gain(sine(466.0, 1.00), 0.45),
                 gain(sine(82.0, 1.00), 0.55))
    trem = [1.0 + 0.30 * math.sin(2.0 * math.pi * 8.0 * i / RATE) for i in range(dis_n)]
    diss = apply_env(gain([diss[i] * trem[i] for i in range(dis_n)], 0.42),
                     tau_env(dis_n, attack=0.030, tau=0.480))

    # ⑤ 次低频 rumble：从撞击之后才起来（0.14s 起）。
    #    上一版从 0 秒就在爬升，把"吸气 → 撞击"的对比抹平了：
    #    实测 0.10s 处的低频已经有 26%，撞击听起来就不像撞击。
    rum_n = n_of(1.21)
    rumble = apply_env(gain(soft_clip(sine(40.0, 1.21), 1.8), 0.09),
                       tau_env(rum_n, attack=0.080, tau=0.680))

    buf = [0.0] * total
    place(buf, rip, 0.000)
    place(buf, swell, 0.020)
    place(buf, impact, 0.120)
    place(buf, diss, 0.340)
    place(buf, rumble, 0.140)
    return ("crisis", buf, 0.68, "危机降临：撕口 + 130→42Hz 撞击 + 7Hz 拍频余韵")


def sfx_era(rng):
    """进化到新阶段：升空 + 三音非谐钟 + 高频闪光，2.20s。

    旧版是一记 110Hz 钟加一点混响，1.4s。它不难听，问题是**类型错了** ——
    它和 buy、achieve 属于同一类：一个音、一下、结束。而进入新阶段是整局里
    第二大的事件（仅次于通关），只给一记钟，玩家听到的是"点了一个按钮"，
    不是"世界往上跳了一阶"。

    新结构四层，各占不同频段，所以叠起来不糊（实测见 WORK_LOG）：
      0.00  升空     48→192Hz 两个八度上行 + tanh，钟形包络在 0.70 处封顶。
                     音高在"升"这件事本身就是"进阶"的听觉隐喻，
                     比任何旋律都直接，也不需要玩家懂乐理。
      0.56  三音钟   A2 / E3 / A3 依次敲响（间隔 60ms），每记仍用
                     1 : 2.76 : 5.40 非谐泛音（1:2:3 会听成风琴）。
                     从低到高的击发顺序让和弦"立"起来，而不是一次砸下来；
                     低音更响，给整段一个重量。
      0.54  闪光     14 颗 3–7kHz 带通噪声粒，随机落在 0.54–1.30s。
                     这是"平淡"的另一半原因：单频钟声没有上方空气感。
                     一层高频碎光才有"时代开启"的空间感，也让它在小喇叭上
                     不至于只剩一个闷响。
      0.00  地基     55 + 82.5Hz 弱正弦 + 慢 LFO，把上面三层托住。
    """
    total = n_of(2.20)

    # ① 升空：低层厚、高层亮。钟形包络峰值落在 0.70 —— 正好在钟声进来之前
    #    收住，两段不抢同一个时间点。
    ris_s = 0.74
    ris_n = n_of(ris_s)
    shape = []
    for i in range(ris_n):
        x = i / max(1, ris_n - 1)
        shape.append((x ** 1.8) * ((1.0 - x) ** 0.25))
    m = max(shape) or 1.0
    shape = [e / m for e in shape]
    riser = stack(soft_clip(chirp(48.0, 192.0, ris_s), 2.2),
                  gain(chirp(96.0, 384.0, ris_s), 0.40))
    riser = apply_env(gain(riser, 0.60), shape)

    # ② 三音钟：A2 / E3 / A3。低音给 0.78 音量，往上依次减 —— 否则三个音
    #    等响时会听成"三个独立音符"，而不是一个从地里长出来的和弦。
    bells = []
    for k, (f0, at) in enumerate(((110.0, 0.56), (164.81, 0.62), (220.0, 0.68))):
        dur = total / RATE - at
        dur = max(0.2, dur)
        bn = n_of(dur)
        parts = []
        for ratio, tau, amp in ((1.00, 0.62, 1.00), (2.76, 0.34, 0.32), (5.40, 0.18, 0.13)):
            parts.append(apply_env(gain(sine(f0 * ratio, dur), amp),
                                   tau_env(bn, attack=0.006, tau=tau)))
        place(bells, gain(stack(*parts), 0.78 - 0.13 * k), at)

    # ③ 闪光：分两层，这是本次实测修正的地方。
    #    第一版只做了 14 颗粒，实测高频段（>2.5kHz）只占 1.3%，和旧版危机
    #    同一个坑：55ms 的粒在 50ms 统计窗里几乎不存在。所以底下补一层
    #    连续的高频"空气"，颗粒只负责在最上面闪。
    spark = []
    sh_n = n_of(1.55)
    shimmer = gain(highpass(white(sh_n, rng), 3500.0), 0.24)
    shimmer = apply_env(shimmer, tau_env(sh_n, attack=0.100, tau=0.650))
    place(spark, shimmer, 0.54)

    # 3b 高音光点：A7 / G7 / C8 / D8 / E8（A 小调五声的高八度）。
    #    只有噪声的话，高频段能量够了但听感是"嘶"不是"亮"—— 噪声没有音高，
    #    耳朵会把它归成背景而不是事件。几颗高音铃才让人"看见光"。
    for k, (f, at, amp) in enumerate(((3136.0, 0.58, 0.13), (3520.0, 0.64, 0.16),
                                      (4186.0, 0.73, 0.14), (4699.0, 0.82, 0.12),
                                      (3136.0, 0.90, 0.10), (5274.0, 0.99, 0.11),
                                      (4186.0, 1.10, 0.09))):
        gl = stack(sine(f, 0.30), gain(sine(f * 2.76, 0.30), 0.18))
        gl = apply_env(gain(gl, amp), tau_env(n_of(0.30), attack=0.002, tau=0.090))
        place(spark, gl, at)

    for k in range(14):
        at = 0.54 + 0.74 * ((k / 13.0) ** 1.4)
        gn = n_of(0.055)
        g = apply_env(gain(bandpass(white(gn, rng), 3500.0, 8000.0), 2.0),
                      tau_env(gn, attack=0.002, tau=0.019))
        place(spark, g, at)

    # ④ 地基：55Hz 与 82.5Hz（五度）弱正弦，0.8Hz 的慢起伏
    pad_n = total
    pad = []
    for i in range(pad_n):
        t = i / RATE
        v = math.sin(2.0 * math.pi * 55.0 * t) * (0.75 + 0.25 * math.sin(2.0 * math.pi * 0.8 * t))
        v += 0.42 * math.sin(2.0 * math.pi * 82.5 * t)
        pad.append(v)
    pad = apply_env(gain(pad, 0.20), tau_env(pad_n, attack=0.035, tau=1.10))

    buf = [0.0] * total
    place(buf, pad, 0.0)
    place(buf, riser, 0.0)
    place(buf, bells, 0.0)
    place(buf, spark, 0.0)

    buf = reverb(buf, 0.075, 0.34, 4)
    tail_taper(buf, 0.42)
    return ("era", buf, 0.60,
            "新阶段：48→192Hz 升空 + 三音非谐钟 + 高频闪光")


def sfx_reward(rng):
    """领取奖励 / 增益：A5→E6 两音上行，300ms。

    比 achieve 短、比 hover 实。奖励是高频重复事件（每次领 buff 都响），
    音色太亮会很快变烦，所以只用两个音、不加混响。
    """
    buf = []
    for i, f in enumerate((880.0, 1318.51)):
        voice = stack(sine(f, 0.24), gain(sine(f * 3.0, 0.24), 0.18))
        voice = apply_env(voice, tau_env(n_of(0.24), attack=0.004, tau=0.070))
        place(buf, voice, i * 0.075)
    return ("reward", buf, 0.34, "领取奖励：两音上行，短而实")


def sfx_speciate(rng):
    """分化出新物种：纯五度琶音 + 生长气声 + 双气泡，0.95s。

    旧版是 480ms 的 330→880Hz 单向扫频加一颗气泡。它平淡的原因和危机旧版
    同源：**一条干净的直线滑上去，那是"界面音"，不是"生物音"**。而且只有
    一颗气泡，听不出"一个变两个"。

    新结构：
      0.00  琶音     A4 → E5 → A5，纯五度堆叠（不是大三度）。这一点是刻意的：
                     纯五度听感"空、开阔"，大三度是"明亮、褒奖"。
                     achieve 已经占了大三度琶音，分化再用就变成同一件事了。
                     每音叠 2 次谐波（0.24）与 3 次（0.08），间隔 58ms，
                     从低到高"长出去"。
      0.08  气声     白噪声由闷渐亮 —— 用两团不同截频的噪声做交叉淡化，
                     等效于一个正在打开的低通滤波器。生物在长大 = 频谱在展开，
                     这是扫频做不到的（扫频只是搬动中心频率，带宽不变）。
      0.44  分裂     两颗短气泡 2150 / 2900Hz，相隔 62ms，第二颗更高更响。
                     一分为二的两个"啵"，比单颗多出"分裂"这个信息。
                     同时垫一层 165Hz（E3）的暖音，给分裂一个"落地"的低频。
      0.50  尾音     一记 A5 钟，tau 0.30 —— 让最后 0.35 秒仍有内容。

    时长从 0.95 收到 0.88：第一版实测 0.65s 之后就已经没声了，那 0.30 秒是
    纯静音。声音的长度应当由"还有没有东西在响"决定，不是由常量决定。
    """
    total = n_of(0.88)

    # ① 纯五度琶音
    arp = []
    for i, f in enumerate((440.0, 659.26, 880.0)):
        dur = 0.62 - 0.07 * i
        an = n_of(dur)
        voice = stack(sine(f, dur), gain(sine(f * 2.0, dur), 0.24),
                      gain(sine(f * 3.0, dur), 0.08))
        voice = apply_env(voice, tau_env(an, attack=0.005, tau=0.190))
        place(arp, gain(voice, 1.0 - 0.10 * i), i * 0.058)

    # ② 生长气声：闷 → 亮（交叉淡化模拟打开的滤波器）
    gn2 = n_of(0.55)
    dull = gain(lowpass(white(gn2, rng), 900.0, 2), 0.30)
    bright = gain(highpass(white(gn2, rng), 3200.0), 0.26)
    grow = [dull[i] * (1.0 - i / gn2) + bright[i] * (i / gn2) for i in range(gn2)]
    grow = apply_env(grow, tau_env(gn2, attack=0.050, tau=0.210))

    # ③ 双气泡
    bub1 = apply_env(gain(sine(2150.0, 0.045), 0.55),
                     tau_env(n_of(0.045), attack=0.001, tau=0.012))
    bub2 = apply_env(gain(sine(2900.0, 0.050), 0.70),
                     tau_env(n_of(0.050), attack=0.001, tau=0.014))

    # ④ 尾音：A5 钟（0.38s）+ 165Hz 暖底。
    #    第一版尾音 tau 只有 0.14，实测 0.65s 处已经掉到 0.9% —— 后面 0.3 秒
    #    是空的。拉长到 0.30 并延后到 0.50 起，尾巴才真的"响到结束"。
    tn = n_of(0.38)
    tail = apply_env(gain(stack(sine(880.0, 0.38), gain(sine(1760.0, 0.38), 0.14)), 0.30),
                     tau_env(tn, attack=0.008, tau=0.300))
    warm = apply_env(gain(sine(165.0, 0.36), 0.22),
                     tau_env(n_of(0.36), attack=0.015, tau=0.240))

    buf = [0.0] * total
    place(buf, arp, 0.000)
    place(buf, grow, 0.080)
    place(buf, bub1, 0.440)
    place(buf, bub2, 0.502)
    place(buf, warm, 0.440)
    place(buf, tail, 0.500)

    buf = reverb(buf, 0.055, 0.26, 2)
    tail_taper(buf, 0.10)
    return ("speciate", buf, 0.48,
            "新物种：纯五度琶音 + 生长气声 + 双气泡")


def sfx_mutate(rng):
    """选择突变：几粒电脉冲 + 180→420Hz 上行底，320ms。

    突变是"基因被改写"，所以用短促噪声粒（噼啪）而不是一个干净的音 ——
    干净的音会听成"购买成功"，和 buy 撞车。
    """
    buf = []
    for k in range(4):
        n = n_of(0.012)
        grain = apply_env(bandpass(white(n, rng), 1200.0, 6000.0),
                          tau_env(n, attack=0.001, tau=0.004))
        place(buf, gain(grain, 0.9 - 0.15 * k), 0.02 + k * 0.048)
    base = apply_env(chirp(180.0, 420.0, 0.26), tau_env(n_of(0.26), attack=0.010, tau=0.100))
    return ("mutate", stack(buf, gain(base, 0.45)), 0.36, "选择突变：噪声粒 + 上行底音")


NEW_BUILDERS = [
    sfx_hover, sfx_tab, sfx_open, sfx_close, sfx_deny,
    sfx_achieve, sfx_crisis, sfx_era, sfx_reward, sfx_speciate, sfx_mutate,
]


# ================================================================ 背景音乐
#
# 为什么要单独一个文件、而不是把音乐塞进 sfx 表：sfx 是一次性 Sound，
# 播完就没了；BGM 要循环，用 raylib 的 Music 流式播放（LoadMusicStreamFromMemory），
# 内存里只留一份 PCM，播放时按缓冲区取。
#
# ---- 无缝循环怎么做到的（这是整段代码里唯一的硬约束）----
# 循环接缝"咔哒"一声，是程序化 BGM 最容易翻车的地方，也是最难自查的地方。
# 根治办法不是事后淡入淡出（那会在接缝处留一段音量凹陷），而是让信号本身
# 在接缝处**恰好回到初值**：
#   所有振荡器频率取整数 Hz，循环长度取整数秒 L=32
#   ⇒ 每个分量的相位 = 2π·f·L 是 2π 的整数倍 ⇒ t=L 与 t=0 完全重合。
# 所以下面的频率全部是整数（220 / 262 / 294 …），不用 261.63 这种
# 12 平均律的精确值（偏差 4 音分，人耳听不出来，但会毁掉循环）。
# 同理，LFO 周期必须能整除 32 秒（用 32 / 16 / 8），交叉淡化也按 4 个 8 秒块
# 环绕处理 —— 第 3 块淡出时绕回开头接第 0 块的淡入。
#
# ---- 音乐上的选择 ----
# A 小调五声音阶（A C D E G），不用导音，没有"要解决"的倾向，适合长时间循环。
# 和声走 Am - F - C - G，是最温和的循环进行；上层音色块每 8 秒换一次，
# 用等功率交叉淡化（sin/cos），不相关信号相加时总功率恒定，不会在换和弦时
# 出现音量凹陷。

BGM_LEN  = 32.0     # 循环长度（秒）——必须整数
BGM_SEG  = 8.0      # 每块和弦时长
BGM_FADE = 1.6      # 交叉淡化时长

# (低音, [上层音])；全部整数 Hz，且都落在 A 小调自然音阶内
BGM_CHORDS = [
    (110, (220, 262, 330)),   # Am : A2 / A3 C4 E4
    (175, (175, 220, 262)),   # F  : F3 / F3 A3 C4
    (131, (196, 262, 330)),   # C  : C3 / G3 C4 E4
    (196, (196, 247, 294)),   # G  : G3 / G3 B3 D4
]

# 拨弦：稀疏的记忆点。间隔 1.4–3.9 秒，太密会抢注意力（这是背景）。
# 最后一个必须早于 32 - 3.5，否则尾音会被循环点切断。
BGM_PLUCKS = [
    (0.60, 440), (2.20, 523), (3.40, 659), (5.00, 587),
    (8.90, 440), (10.50, 392), (11.90, 523),
    (17.20, 440), (18.60, 587), (20.00, 659),
    (24.50, 392), (26.10, 440), (27.40, 523), (28.50, 659),
]

# 气泡：培养皿的"水感"。噪声不满足整数周期条件，所以每个都必须
# 在循环点之前完全衰减到零 —— 全部安排在 30 秒前。
BGM_BUBBLES = [(4.10, 0.18), (13.30, 0.16), (21.70, 0.20), (29.90, 0.14)]


def place_loop(dst, src, at_s):
    """环绕叠加：越过结尾的部分绕回开头。交叉淡化块跨越循环点时要靠它。"""
    n = len(dst)
    off = int(round(at_s * RATE))
    for i, v in enumerate(src):
        dst[(off + i) % n] += v
    return dst


def render_bgm():
    n = n_of(BGM_LEN)
    out = [0.0] * n

    # ---- 持续层：次低音 + 高位空气，全程不变（所以能直接逐样本算）----
    # 55Hz 是整段的"地基"，82Hz 给它一点厚度；两个 LFO 周期分别是 32s 与 16s，
    # 都能整除循环长度。
    # 地基音量刻意压到 0.13：上一版是 0.22，实测它把四个和弦的低音全盖住了 ——
    # 32 秒里只剩一个嗡嗡的 55Hz，Am-F-C-G 的进行听不出来，音乐退化成氛围噪音。
    # 有和声走向才叫 BGM，没有就只是"一段低频"。
    for i in range(n):
        t = i / RATE
        sub = math.sin(2 * math.pi * 55.0 * t) * (0.85 + 0.15 * math.sin(2 * math.pi * t / 32.0))
        sub += 0.35 * math.sin(2 * math.pi * 82.0 * t)
        air = 0.055 * math.sin(2 * math.pi * 659.0 * t) * (0.7 + 0.3 * math.sin(2 * math.pi * t / 8.0))
        air += 0.040 * math.sin(2 * math.pi * 784.0 * t) * (0.7 + 0.3 * math.cos(2 * math.pi * t / 8.0))
        out[i] = sub * 0.13 + air

    # ---- 和声块：每块单独渲染后环绕叠加（块与块之间有交叉淡化）----
    span = BGM_SEG + BGM_FADE
    span_n = n_of(span)
    fade_n = n_of(BGM_FADE)
    for ci, (root, notes) in enumerate(BGM_CHORDS):
        start = ci * BGM_SEG - BGM_FADE * 0.5
        buf = [0.0] * span_n
        # 上层三个音：每个都用一对相差 0.0625Hz 的振荡器，拍频周期 16 秒，
        # 听感上像 "弦在慢慢呼吸"，比单个静态正弦活得多。
        for ni, f in enumerate(notes):
            det = 0.0625          # 失谐量 = 2/32 Hz：拍频周期 16s，整除循环
            ph = ni * 0.9 + ci * 0.4
            for i in range(span_n):
                t = start + i / RATE
                v = math.sin(2 * math.pi * f * t) + math.sin(2 * math.pi * (f + det) * t)
                buf[i] += 0.040 * v * (0.60 + 0.40 * math.sin(2 * math.pi * 2.0 * t / BGM_LEN + ph))
        # 低音单独一层：单振荡器（不和自己拍），音量压过 sub 地基 ——
        # 它是四个和弦之间唯一能分辨的东西，弱了就听不出进行。
        for i in range(span_n):
            buf[i] += 0.130 * math.sin(2 * math.pi * root * (start + i / RATE))
        # 等功率交叉淡化：sin/cos 互补，a²+b²=1
        for i in range(span_n):
            if i < fade_n:
                g = math.sin(0.5 * math.pi * i / fade_n)
            elif i >= span_n - fade_n:
                g = math.cos(0.5 * math.pi * (i - (span_n - fade_n)) / fade_n)
            else:
                g = 1.0
            buf[i] *= g
        place_loop(out, buf, start)

    # ---- 拨弦：指数衰减，起音留 6ms 防止"哒" ----
    for at, f in BGM_PLUCKS:
        d = 3.4
        voice = stack(sine(f, d), gain(sine(f * 2.0, d), 0.26), gain(sine(f * 3.0, d), 0.09))
        voice = apply_env(gain(voice, 0.30), tau_env(n_of(d), attack=0.006, tau=0.42))
        place_loop(out, voice, at)

    # ---- 气泡：带通噪声 + 一颗短正弦，衰减极快 ----
    rng = random.Random(SEED + 991)
    for at, d in BGM_BUBBLES:
        m = n_of(d)
        bub = apply_env(gain(bandpass(white(m, rng), 800.0, 2600.0), 0.34),
                        tau_env(m, attack=0.002, tau=0.026))
        bub = stack(bub, apply_env(gain(sine(1400.0, d), 0.42),
                                   tau_env(m, attack=0.001, tau=0.018)))
        place_loop(out, bub, at)

    # ---- 收尾：去直流 + 归一化。**不做首尾淡出**，那是音效的做法，
    # 用在循环音乐上会在接缝处留一段音量凹陷。无缝靠整数周期保证。----
    mean = sum(out) / len(out)
    out = [x - mean for x in out]
    peak = max(abs(x) for x in out)
    if peak > 1e-9:
        out = [x * (0.80 / peak) for x in out]
    return out


def wav_bytes(samples):
    return len(samples) * 2 + 44


def main():
    check_only = "--check" in sys.argv
    os.makedirs(OUT, exist_ok=True)

    # ---- 初版三个，波形保持原样，只在末尾加 3ms 收尾（见 fade_out 注释） ----
    legacy = {
        "click":  fade_out(tone(760.0, 0.07, amp=0.22, decay=40.0)),
        "buy":    fade_out(mix(tone(440.0, 0.12, amp=0.26, decay=22.0),
                               tone(660.0, 0.14, amp=0.22, decay=18.0), int(RATE * 0.07))),
    }
    evolve = []
    for i, f in enumerate((392.0, 523.25, 659.25, 784.0)):
        evolve = mix(evolve, tone(f, 0.22, amp=0.20, decay=12.0), int(RATE * 0.09 * i))
    legacy["evolve"] = fade_out(evolve)

    total = 0
    print("%-10s %6s %6s %8s  %s" % ("name", "dur", "peak", "bytes", "说明"))
    for name, samples in legacy.items():
        dur = len(samples) / RATE
        peak = max(abs(x) for x in samples) if samples else 0.0
        total += wav_bytes(samples)
        print("%-10s %5.2fs %6.2f %8d  %s" % (name, dur, peak, wav_bytes(samples),
                                             "初版波形 + 末尾 3ms 收尾"))
        if not check_only:
            write_wav(os.path.join(OUT, name + ".wav"), samples)

    # ---- 新增 11 个 ----
    for idx, fn in enumerate(NEW_BUILDERS):
        # 种子必须只由序号决定：Python 的 hash(str) 受 PYTHONHASHSEED 影响，
        # 每次进程启动都不一样，用它做种会让同一脚本两次跑出不同字节。
        rng = random.Random(SEED + idx * 7919)
        name, buf, peak, desc = fn(rng)
        buf = finish(buf, peak)
        total += wav_bytes(buf)
        print("%-10s %5.2fs %6.2f %8d  %s" % (name, len(buf) / RATE, peak, wav_bytes(buf), desc))
        if not check_only:
            write_wav(os.path.join(OUT, name + ".wav"), buf)

    print("\n共 %d 个音效，约 %.0f KB%s"
          % (len(legacy) + len(NEW_BUILDERS), total / 1024,
             "（--check 未写文件）" if check_only else " → " + OUT))

    # ---- 背景音乐（单独目录，因为它是 Music 流，不是一次性 Sound）----
    print("\n背景音乐：%.1fs 循环，%d 块和弦" % (BGM_LEN, len(BGM_CHORDS)))
    print("  块进行：", " - ".join(
        ["Am", "F", "C", "G"][:len(BGM_CHORDS)]), " ｜ 拨弦 %d 颗，气泡 %d 颗"
        % (len(BGM_PLUCKS), len(BGM_BUBBLES)))
    if check_only:
        # 逐样本合成 32 秒需要几十秒，--check 只是看参数，跳过实际渲染。
        print("  （--check 跳过渲染）")
    else:
        os.makedirs(BGM_OUT, exist_ok=True)
        t0 = time.time()
        bgm = render_bgm()
        path = os.path.join(BGM_OUT, "main.wav")
        write_wav(path, bgm)
        seam = abs(bgm[0] - bgm[-1])
        print("  main      %5.2fs  peak=%.2f  %8d 字节  接缝差 %.4f  合成 %.1fs  → %s"
              % (len(bgm) / RATE, max(abs(x) for x in bgm), wav_bytes(bgm), seam,
                 time.time() - t0, path))


if __name__ == "__main__":
    main()
