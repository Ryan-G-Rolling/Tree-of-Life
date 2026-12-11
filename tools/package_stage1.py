"""Package the independent stage-one source and report, excluding all player/test data."""
from pathlib import Path
import hashlib
import zipfile

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'stage1'
DEST = ROOT / 'deliverables/stage1'
TITLE = '生命之树-第一阶段'


def main():
    report = DEST / '课程设计作品系统设计与初步实现.docx'
    executable = SOURCE / 'TreeOfLife-Stage1.exe'
    if not report.is_file() or not executable.is_file():
        raise SystemExit('Build the prototype and report before packaging.')
    allowed = ['src', 'include', 'data', 'assets', 'tests', 'tools']
    files = []
    for folder in allowed:
        files.extend(p for p in (SOURCE / folder).rglob('*') if p.is_file() and '__pycache__' not in p.parts)
    for name in ['Makefile', 'build.ps1', 'build.bat', 'README.md', 'PROVENANCE.md', 'VALIDATION.md', 'TreeOfLife-Stage1.exe']:
        files.append(SOURCE / name)
    notice = '''生命之树 · 第一阶段提交材料

课程设计作品系统设计与初步实现.docx：按老师模板填写的报告。
项目源码/：第一阶段独立工程，含源码、测试、构建脚本、运行资源和可执行程序。
双击 项目源码/TreeOfLife-Stage1.exe 运行，旁边 assets 目录不可删除。

提交前请补齐：
1. 报告中三位成员的姓名、学号、院系。
2. 三位成员各自核对“组员思考”，补充本人理解。
3. 项目源码/include/team.h 中的制作人员信息，修改后重新构建。
4. 压缩包重命名为“全部组员学号姓名＋生命之树”，每位学号在姓名前。

提交位置：FTP 课程文件夹/课程设计第一阶段结果。
截止：2026-12-13 23:59。
本包未包含完整版程序、完整版个人数据、测试存档或临时构建文件。
'''
    target = DEST / '生命之树-第一阶段-待补成员信息.zip'
    sums = []
    with zipfile.ZipFile(target, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=6) as z:
        z.write(report, f'{TITLE}/{report.name}')
        sums.append((report.name, hashlib.sha256(report.read_bytes()).hexdigest()))
        for p in sorted(files):
            rel = p.relative_to(SOURCE).as_posix()
            z.write(p, f'{TITLE}/项目源码/{rel}')
            sums.append((f'项目源码/{rel}', hashlib.sha256(p.read_bytes()).hexdigest()))
        z.writestr(f'{TITLE}/提交前说明.txt', notice)
        z.writestr(f'{TITLE}/SHA256SUMS.txt', ''.join(f'{digest}  {name}\n' for name, digest in sums))
    (DEST / '提交前说明.txt').write_text(notice, encoding='utf-8')
    with zipfile.ZipFile(target) as z:
        assert z.testzip() is None
        assert not any('/build/' in n or '/saves/' in n or n.endswith('.sav') for n in z.namelist())
    print(f'{target}\n{len(files)} project files, {target.stat().st_size:,} bytes')


if __name__ == '__main__':
    main()
