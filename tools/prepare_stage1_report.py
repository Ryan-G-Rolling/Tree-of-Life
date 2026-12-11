"""Fill the supplied Word template; identity and personal reflection remain reviewable."""
from pathlib import Path
from docx import Document
from docx.oxml import OxmlElement

ROOT = Path(__file__).resolve().parents[1]
def replace(p, text):
    if p.runs:
        # Keep paragraph properties and every run's formatting. The first text
        # span is the heading label; later spans contain the template's hints.
        target = next((r for r in p.runs if r.text), p.runs[0])
        for run in p.runs:
            run.text = text if run._r is target._r else ''
    else:
        p.add_run(text)


def cell_text(cell, text):
    replace(cell.paragraphs[0], text)


def main():
    template = ROOT / 'docs/coursework/课程设计作品系统设计与初步实现.docx'
    out = ROOT / 'deliverables/stage1'
    out.mkdir(parents=True, exist_ok=True)
    doc = Document(template)
    p = doc.paragraphs
    replace(p[2], '作品名称：生命之树（Tree of Life）    第一阶段原型')
    replace(p[4], '项目目标')
    replace(p[5], '我们计划用 C 语言和 raylib 制作一款生物进化增量游戏。玩家从原始细胞开始，'
            '通过点击和自动生产积累 ATP、生物量、DNA，选择突变和物种分化，并观察环境对不同生命特征的影响。'
            '第一阶段先打通“资源积累—基础升级—突变—分化—保存进度”的流程，验证三个模块能否配合工作。')
    replace(p[7], '小组成员（三人）')
    names = doc.tables[0]
    for i, role in enumerate(('A：核心引擎、资源与存档', 'B：进化规则与环境', 'C：图形界面与交互'), 1):
        cell_text(names.cell(i, 0), role + '\n姓名：待填写')
        cell_text(names.cell(i, 1), '学号：待填写')
    names._tbl.remove(names.rows[-1]._tr)
    replace(p[8], '院系：待填写。')
    replace(p[10], '技术方案')
    replace(p[11], '程序采用 C11 和 raylib 5.5，按核心控制、演化规则、图形交互分成 A/B/C 三部分。'
            'GameState 汇总资源、活跃物种、候选突变和环境计时；SpeciesState 记录物种编号、种群和已有突变。'
            '数据使用结构体、枚举和固定长度数组，平衡数值集中在 data/balance.h。\n'
            '界面把输入转换为 GameAction，A 校验后调用 B 的规则，通过 ActionResult 返回结果。'
            '失败时不提交临时状态。逻辑按 0.1 秒固定步推进，绘制按帧刷新。'
            '突变先过滤前置条件，再按权重抽取不重复候选；环境根据生物特征计算适应倍率。'
            '存档使用二进制文件，检查标识、版本、数据长度和字段，再将临时文件替换为正式存档。')
    replace(p[13], '模块功能、接口与组员分工')
    data = [
        ('A：初始化、固定步推进、资源收支、基础升级；协调 B 的突变与分化。',
         'game_init\ngame_update\ngame_apply_action\neconomy_click_atp', 'Member A\n姓名待填写'),
        ('A：单槽存档、版本和数据检查、写入失败保护；读档不破坏当前状态。',
         'save_write\nsave_read\nsave_probe', 'Member A\n姓名待填写'),
        ('B：物种与突变表、候选生成、分化前置、产率和环境适应计算。',
         'species_get\nevolution_*\nenvironment_*', 'Member B\n姓名待填写'),
        ('C：主窗口、资源和环境显示、升级按钮、突变/分化页面、鼠标与键盘输入。',
         'ui_init\nui_update\nui_render\nui_shutdown', 'Member C\n姓名待填写'),
    ]
    table = doc.tables[1]
    for i, row in enumerate(data, 1):
        for j, text in enumerate(row):
            cell_text(table.cell(i, j), text)
    # Keep each module entry together while retaining the supplied table styling.
    for row in table.rows:
        props = row._tr.get_or_add_trPr()
        props.append(OxmlElement('w:cantSplit'))
    table.rows[0]._tr.get_or_add_trPr().append(OxmlElement('w:tblHeader'))
    replace(p[16], '组员思考')
    replace(p[17], '以下三项是结合本版实现整理的设计问题，需各成员阅读代码后核对，并补充自己的理解。')
    replace(p[18], 'A：目前直接保存 GameState 结构体，虽然有版本和长度检查，但不同编译器的结构体填充和数据布局可能不同。'
            '后续需要判断是否改为逐字段序列化；还要验证保存过程中被中断时，原存档能否保留。')
    replace(p[19], 'B：候选已经固定并保证不重复，但增加物种和突变后，前置条件可能让某条路线长期等不到必要突变。'
            '需要用不同随机种子检查可达性和等待时间；当前两条路线通过不代表扩充后仍然平衡。')
    replace(p[20], 'C：窗口按比例缩放后，鼠标命中位置需要使用同一套坐标变换。'
            '小窗口下的文字和按钮能否保持可读、弹层是否会误触底层按钮，还需要在不同分辨率设备上继续验证。')
    replace(p[21], '个人补充：A【待本人确认】；B【待本人确认】；C【待本人确认】。')
    replace(p[24], '本次提交包含可独立运行的第一阶段原型。已有五个物种、八个突变、常态海洋和全球变暖两个环境状态；'
            '可从原始细胞选择蓝细菌或化能细菌，再分别进入藻类真核生物或原生捕食者。')
    replace(p[25], 'A 部分：已接通初始化、点击与自动生产、三类升级、突变和分化操作的校验与状态提交，以及单槽保存/读取。'
            'B 部分：已接通基础物种和突变数据、候选锁定、分化条件、资源产率及环境适应计算。'
            'C 部分：已完成培养皿主页面、三资源显示、机能升级、突变与分化选择、暂停和文件操作入口。')
    replace(p[26], '验证：本机 Windows x64 严格编译通过；核心测试覆盖失败回滚、固定步一致性、候选保持、存档往返、'
            '错误版本拒绝和环境适应差异。固定种子的自动操作分别用约 305 秒和 318 秒完成两条路线；'
            '这只是指定策略的检查结果，不能代表所有玩家的体验。四个主要页面已进行截图检查。')
    replace(p[27], '本版尚未开放纪元结算、永久强化、额外谱系、理念科技、成就和多槽管理。'
            '共享结构和部分依赖接口保留了扩展位置。另一台实体电脑的兼容性、更多随机路线与完整玩法平衡仍待验证。'
            '成员身份信息和个人思考需在提交前补齐。')
    # Keep section titles and the table with their content, avoiding a stranded table header
    # and a two-line spill onto the last page in the supplied template.
    p[12].paragraph_format.page_break_before = True
    p[23].paragraph_format.page_break_before = True
    doc.core_properties.title = '生命之树：课程设计作品系统设计与初步实现'
    doc.core_properties.author = 'Tree of Life 小组（成员待填写）'
    doc.core_properties.subject = '第一阶段提交报告；成员信息及个人思考待确认'
    # Remove template's fixed blank-only trailing page breaks, not its typography.
    target = out / '课程设计作品系统设计与初步实现.docx'
    doc.save(target)
    print(target)


if __name__ == '__main__':
    main()
