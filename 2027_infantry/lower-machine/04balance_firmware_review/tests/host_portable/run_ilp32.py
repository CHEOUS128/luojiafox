"""Run unchanged host regressions with 32-bit integers/pointers and SSE float evaluation."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cc', default=os.environ.get('CC', 'gcc'))
    parser.add_argument('--sysroot', type=Path, help='Optional extracted 32-bit Ubuntu development packages; nothing is installed')
    parser.add_argument('--foundation-only', action='store_true')
    parser.add_argument('--out', type=Path)
    args = parser.parse_args()
    if sys.platform != 'linux' or platform.machine() not in ('x86_64', 'amd64'):
        parser.error('This entry requires a Linux x86_64 host capable of running 32-bit executables.')
    compiler = shutil.which(args.cc)
    if not compiler:
        parser.error('GCC compiler not found: ' + args.cc)
    compiler = str(Path(compiler).resolve())
    root = Path(__file__).resolve().parents[2]
    version = subprocess.run([compiler, '--version'], capture_output=True, text=True, check=True).stdout.splitlines()[0]
    options = ['-m32', '-msse2', '-mfpmath=sse', '-fexcess-precision=standard']
    if args.sysroot:
        sysroot = args.sysroot.resolve()
        major = subprocess.run([compiler, '-dumpversion'], capture_output=True, text=True, check=True).stdout.strip().split('.')[0]
        gcc_lib = sysroot / f'usr/lib/gcc/x86_64-linux-gnu/{major}/32'
        if not (gcc_lib / 'libgcc.a').is_file() or not (sysroot / 'usr/lib32/crt1.o').is_file():
            parser.error('The extracted sysroot does not contain matching 32-bit GCC startup/development files.')
        options += [f'--sysroot={sysroot}', '-B' + str(gcc_lib) + '/',
                    '-B' + str(sysroot / 'usr/lib32') + '/',
                    '-isystem', str(sysroot / 'usr/include/x86_64-linux-gnu')]
    print('ILP32/SSE host regression: production types and source are unchanged; no ARM firmware is built.', flush=True)
    with tempfile.TemporaryDirectory(prefix='luojiafox-host-ilp32-') as directory:
        directory = Path(directory)
        probe = directory / 'probe.c'
        probe.write_text(
            '#include <stdint.h>\n#include <stdio.h>\n#include <float.h>\n'
            f'#include "{(root / "src/common/include/firmware_types.h").as_posix()}"\n'
            '_Static_assert(sizeof(void*) == 4 && sizeof(long) == 4 && sizeof(int64_t) == 8, "ILP32 required");\n'
            '_Static_assert(FLT_EVAL_METHOD == 0, "Use declared float/double precision, not x87 extended precision");\n'
            'int main(void) { printf("pointer=%zu long=%zu int64=%zu FLT_EVAL_METHOD=%d\\n", sizeof(void*), sizeof(long), sizeof(int64_t), FLT_EVAL_METHOD); return 0; }\n',
            encoding='utf-8')
        compile_probe = subprocess.run([compiler, *options, '-std=c11', str(probe), '-o', str(directory / 'probe')], capture_output=True, text=True)
        if compile_probe.returncode:
            print(compile_probe.stderr, end='', file=sys.stderr)
            print('ILP32 development files/runtime are unavailable; no regression case was skipped or marked passed.', file=sys.stderr)
            return compile_probe.returncode
        abi = subprocess.run([str(directory / 'probe')], capture_output=True, text=True, check=True).stdout.strip()
        print(abi, flush=True)
        wrapper = directory / 'gcc-ilp32'
        wrapper.write_text(
            '#!' + sys.executable + '\nimport os, sys\n'
            f'compiler = {compiler!r}\noptions = {options!r}\n'
            'os.execv(compiler, [compiler, *options, *sys.argv[1:]])\n', encoding='utf-8')
        wrapper.chmod(0o700)
        command = [sys.executable, str(root / 'tests/run.py'), '--cc', str(wrapper)]
        if args.foundation_only:
            command.append('--foundation-only')
        result = subprocess.run(command, cwd=root, capture_output=True, text=True)
    print(result.stdout, end='')
    print(result.stderr, end='', file=sys.stderr)
    report = {
        'schema': 'luojiafox-linux-ilp32-sse-host-test-v1',
        'passed': result.returncode == 0, 'exit_code': result.returncode,
        'compiler': version, 'compiler_options': options,
        'abi_probe': abi,
        'scope': 'foundation-only' if args.foundation_only else 'all existing tests/run.py host regressions',
        'production_sources_modified': False, 'types_replaced': False,
        'upstream_runner_sha256': hashlib.sha256((root / 'tests/run.py').read_bytes()).hexdigest(),
        'firmware_types_sha256': hashlib.sha256((root / 'src/common/include/firmware_types.h').read_bytes()).hexdigest(),
        'pass_messages': [line for line in result.stdout.splitlines() if line.startswith('PASS')],
        'warning_lines': [line.strip() for line in result.stderr.splitlines() if 'warning:' in line],
        'full_arm_firmware_built': False, 'official_connected': False,
        'limits': 'x86 ILP32/SSE software tests, not ARM code generation, interrupt timing, STM32 execution or official interface validation.',
    }
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
    print(json.dumps({'passed': report['passed'], 'pass_groups': len(report['pass_messages']),
                      'warning_lines': len(report['warning_lines']), 'types_replaced': False, 'full_arm_firmware_built': False}))
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
