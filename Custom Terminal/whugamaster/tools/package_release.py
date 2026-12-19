"""Build the offline Windows room package; standard-library Python only.

No research programs, raw evidence, local credentials or runtime sessions enter it.
Arena derivatives retain their upstream notice and are shared in the local QQ
runtime package, not committed to the source repository or uploaded as a release.
"""
import argparse
import hashlib
import json
import shutil
import tempfile
import zipfile
from datetime import datetime, timezone, timedelta
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def sha(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def package(output, crt):
    output = output.resolve()
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='whuga-release-') as scratch:
        folder = Path(scratch) / 'whugamaster'
        folder.mkdir()

        def copy(source, relative):
            if not source.is_file():
                raise FileNotFoundError(source)
            target = folder / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, target)

        copy(ROOT / 'whugamaster.exe', 'whugamaster.exe')
        for source in (ROOT / 'autoaim_bridge/bin').rglob('*'):
            relative = source.relative_to(ROOT / 'autoaim_bridge/bin')
            if source.is_file() and 'runtime' not in relative.parts and source.name not in ['.gitattributes', 'whuga-autoaim-worker.exe', 'source-manifest.json']:
                copy(source, Path('autoaim_bridge/bin') / relative)
        for name in ['msvcp140.dll', 'msvcp140_1.dll', 'msvcp140_2.dll',
                     'vcruntime140.dll', 'vcruntime140_1.dll', 'concrt140.dll']:
            copy(crt / name, Path('autoaim_bridge/bin') / name)
        arena = ROOT.parent / 'luojiamaster/程序/arena'
        for name in ['league.mesh', 'light.mesh']:
            source = ROOT / 'arena' / name
            copy(source if source.is_file() else arena / name, Path('arena') / name)
        copy(ROOT / 'arena/game-cup-static.mesh', 'arena/game-cup-static.mesh')
        copy(ROOT / 'arena/buildings-v1.json', 'arena/buildings-v1.json')
        copy(arena / 'NOTICE.md', 'arena/NOTICE.md')
        copy(ROOT / 'README.md', 'README.md')
        copy(ROOT / 'autoaim_bridge/README.md', 'autoaim_bridge/README.md')
        for source in (ROOT / 'docs').rglob('*'):
            if source.is_file() and source.suffix.lower() in ['.md', '.txt', '.pdf', '.png', '.jpg', '.html']:
                copy(source, Path('docs') / source.relative_to(ROOT / 'docs'))
        records = ROOT / '开发记录'
        for name in ['README.md', '建筑开发历史.txt', '建筑开发历史.pdf']:
            copy(records / name, Path('开发记录') / name)
        for name in ['README.md', '正常版之后全部自瞄研究汇总.pdf', '正常版之后全部自瞄研究汇总.txt', '方案与实验总表.csv']:
            copy(records / '自瞄研究' / name, Path('开发记录/自瞄研究') / name)
        # The player package contains finished reading material, not work-in-
        # progress checkpoints, diagnostic fixture snapshots or old experiments.
        report_folder = records / '建筑规则整合_20261202'
        for name in ['阶段汇报.txt', '阶段汇报.pdf', '给老师的简短汇报.txt', '发布记录.txt',
                     '文档整理清单.txt', '文档保留校验.json', '教程链接检查.json', '集成验收.json', '后续维护_20261203.json']:
            copy(report_folder / name, Path('开发记录/建筑规则整合_20261202') / name)
        (folder / '先看这里.txt').write_text(
            '珞珈狐 whugamaster · Windows x64 局域网游戏\n\n'
            '1. 完整解压这个压缩包，不要只拖出 EXE。\n'
            '2. 房主双击 whugamaster.exe，选择玩法并建立房间。\n'
            '3. 队友连接同一个 WiFi，在 Edge/Chrome 打开房主复制的网址。无外网也能玩。\n'
            '4. 选不同席位加入，按 F11 全屏。WASD移动，鼠标转头，左键发射，R切换车辆自瞄。\n'
            '5. 建筑更新在“超级对抗赛·阵地争夺”中体验；基地、前哨暂用手动瞄准。\n'
            '6. 飞镖、无人机尚未加入，本包不是官方 UA 游戏。\n\n'
            '房主需 Windows 10/11 x64、.NET Framework 4.x 和支持 WebGL2 的浏览器；'
            '无需安装 Python、Node、VS 或训练模型。队友只需浏览器。\n'
            '地图和依赖已附带，保留 arena/NOTICE.md 与 autoaim_bridge/bin/licenses。\n'
            '更多操作、规则、开发及接入边界见 docs 文件夹（先读 README.md）。\n'
            '大量历史实验逐发数据只在 GitHub 源码中保留，未塞进这个运行包。\n'
            '更新前完全退出房主EXE，再更换资源并重新打开；建立新房后浏览器 Ctrl+F5 刷新。\n', encoding='utf-8-sig')
        (folder / '运行库说明.txt').write_text(
            '算法进程使用 Microsoft Visual C++ 2015–2022 x64 应用本地运行库。\n'
            '这些 DLL 来自维护电脑 Visual Studio 的 VC/Redist/MSVC/x64/Microsoft.VC143.CRT，'
            '随本应用提供，不修改或安装系统运行库。\n'
            'Microsoft runtime: https://learn.microsoft.com/cpp/windows/redistributing-visual-cpp-files\n'
            'OpenCV 与算法源码许可见 autoaim_bridge/bin/licenses。\n', encoding='utf-8-sig')
        files = [{'path': str(p.relative_to(folder)).replace('\\', '/'),
                  'bytes': p.stat().st_size, 'sha256': sha(p)}
                 for p in sorted(folder.rglob('*')) if p.is_file()]
        manifest = {'schema': 'whuga-offline-package-v1',
                    'createdAt': datetime.now(timezone(timedelta(hours=8))).isoformat(),
                    'platform': 'windows-x64', 'files': files}
        (folder / 'package-manifest.json').write_text(json.dumps(manifest, ensure_ascii=False, indent=2), encoding='utf-8')
        with zipfile.ZipFile(output, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=6) as archive:
            for source in sorted(folder.rglob('*')):
                if source.is_file():
                    archive.write(source, source.relative_to(folder.parent).as_posix())
        with zipfile.ZipFile(output) as archive:
            assert archive.testzip() is None
            for record in files:
                data = archive.read('whugamaster/' + record['path'])
                assert len(data) == record['bytes']
                assert hashlib.sha256(data).hexdigest() == record['sha256']
        result = {'archive': str(output), 'bytes': output.stat().st_size,
                  'sha256': sha(output), 'files': len(files),
                  'hostSha256': sha(ROOT / 'whugamaster.exe'),
                  'workerSha256': sha(ROOT / 'autoaim_bridge/bin/whuga-autoaim-game.exe')}
        output.with_suffix('.sha256.txt').write_text(result['sha256'] + '  ' + output.name + '\n', encoding='ascii')
        print(json.dumps(result, ensure_ascii=False, indent=2))
        return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--crt-dir', type=Path, required=True)
    args = parser.parse_args()
    package(args.output, args.crt_dir)
