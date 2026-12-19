"""Check the frozen handoff and archived sources without rewriting old manifests."""
import argparse
import hashlib
import json
import subprocess
from pathlib import Path


def sha(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--repo', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    repo = args.repo.resolve()
    package = Path(__file__).resolve().parent / '参赛迁回交接_20261219'
    manifest = json.loads((package / 'package-manifest.json').read_text(encoding='utf-8-sig'))
    attachments = []
    for row in manifest['files']:
        file = (package / row['path']).resolve()
        if not file.is_relative_to(package.resolve()):
            raise ValueError('Attachment path escapes frozen package')
        actual = sha(file)
        if file.stat().st_size != row['bytes'] or actual != row['sha256']:
            raise ValueError('Frozen attachment changed: ' + row['path'])
        attachments.append(row['path'])
    candidate = json.loads((package / 'A1/candidate-manifest.json').read_text(encoding='utf-8-sig'))
    original = repo / '2026_infantry/autoaim/my_lf_INF_20261025'
    sources = []
    for row in candidate['files']:
        file = original / row['path']
        if row['new']:
            if file.exists():
                raise ValueError('A1 already applied or archived source drifted: ' + row['path'])
        elif sha(file) != row['originalSha256']:
            raise ValueError('Archived source drift: ' + row['path'])
        sources.append(row['path'])
    patch = package / 'A1/A1-frame-slot-candidate.patch'
    run = subprocess.run(['git', 'apply', '--check', '--directory=2026_infantry', str(patch)],
                         cwd=repo, capture_output=True, text=True)
    if run.returncode:
        raise ValueError(run.stderr)
    report = {'schema': 'ua-handoff-layout-check-v1', 'passed': True,
              'historicalPackageUnchanged': True, 'attachments': attachments,
              'archivedSourceFiles': sources, 'archiveSource': str(original),
              'patchSha256': sha(patch), 'patchApplicableTo2026Archive': True,
              'appliedToArchive': False, 'newShots': 0,
              'fullCudaEntryCompiled': False, 'officialEntryValidated': False,
              'note': 'Fresh read-only relocation check; original manifests/results remain unchanged.'}
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
    print(json.dumps({'passed': True, 'attachments': len(attachments),
                      'archivedSourceFiles': len(sources), 'newShots': 0}))


if __name__ == '__main__':
    main()
