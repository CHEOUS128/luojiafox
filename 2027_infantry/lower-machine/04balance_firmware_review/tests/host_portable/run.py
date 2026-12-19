"""Explicit Linux LP64 regression adapter; no production firmware source is patched."""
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
    parser.add_argument('--foundation-only', action='store_true')
    parser.add_argument('--out', type=Path, help='Optional JSON result outside the source tree')
    args = parser.parse_args()
    if sys.platform != 'linux' or platform.machine() not in ('x86_64', 'amd64'):
        parser.error('This entry is only for Linux x86_64 LP64 host tests; it does not build ARM firmware.')
    compiler = shutil.which(args.cc)
    if not compiler:
        parser.error('GCC or Clang host compiler not found: ' + args.cc)
    compiler = str(Path(compiler).resolve())
    here = Path(__file__).resolve().parent
    root = here.parents[1]
    adapter = here / 'linux_types.h'
    version = subprocess.run([compiler, '--version'], capture_output=True, text=True, check=True).stdout.splitlines()[0]
    print('Linux LP64 test-only stdint adapter enabled; ARM firmware types are unchanged.', flush=True)
    with tempfile.TemporaryDirectory(prefix='luojiafox-host-portable-') as directory:
        wrapper = Path(directory) / 'gcc-host-adapter'
        wrapper.write_text(
            '#!' + sys.executable + '\n'
            'import os, sys\n'
            f'compiler = {compiler!r}\n'
            f'adapter = {str(adapter)!r}\n'
            "os.execv(compiler, [compiler, '-DLUOJIAFOX_LP64_HOST_TEST=1', '-include', adapter, *sys.argv[1:]])\n",
            encoding='utf-8')
        wrapper.chmod(0o700)
        command = [sys.executable, str(root / 'tests/run.py'), '--cc', str(wrapper)]
        if args.foundation_only:
            command.append('--foundation-only')
        result = subprocess.run(command, cwd=root, capture_output=True, text=True)
    print(result.stdout, end='')
    print(result.stderr, end='', file=sys.stderr)
    report = {
        'schema': 'luojiafox-linux-lp64-host-test-v1',
        'passed': result.returncode == 0,
        'exit_code': result.returncode,
        'compiler': version,
        'scope': 'foundation-only' if args.foundation_only else 'all existing tests/run.py host regressions',
        'production_sources_modified': False,
        'adapter_enabled': True,
        'adapter_sha256': hashlib.sha256(adapter.read_bytes()).hexdigest(),
        'upstream_runner_sha256': hashlib.sha256((root / 'tests/run.py').read_bytes()).hexdigest(),
        'pass_messages': [line for line in result.stdout.splitlines() if line.startswith('PASS')],
        'warning_lines': [line.strip() for line in result.stderr.splitlines() if 'warning:' in line],
        'known_lp64_boundary': 'Original user_lib.c invSqrt casts float* to long*: long is 8 bytes on this host and 4 bytes on ARM. Warnings are retained; this does not validate that function or the ARM ABI.',
        'full_arm_firmware_built': False,
        'official_connected': False,
    }
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
    print(json.dumps({'passed': report['passed'], 'pass_groups': len(report['pass_messages']),
                      'warning_lines': len(report['warning_lines']), 'full_arm_firmware_built': False}))
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
