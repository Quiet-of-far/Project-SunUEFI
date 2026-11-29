"""Build the Piano Iris VA-API driver as a native Arch package."""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))

import build_arch_package
from build.cache import sha
from build_piano_runtime_helpers import source_patches


def recipe(output):
    output.mkdir(parents=True, exist_ok=True)
    template = ROOT / 'linux/bsp/arch/iris-vaapi/PKGBUILD'
    series = ROOT / 'patches/iris-vaapi/0.2.0/series.json'
    patches = source_patches(series)
    for patch in patches:
        shutil.copyfile(patch, output / patch.name)
    (output / 'PKGBUILD').write_text(
        template.read_text() +
        '\nsource+=(' + ' '.join(patch.name for patch in patches) + ')\n' +
        'sha256sums+=(' + ' '.join(
            sha(patch) for patch in patches) + ')\n')
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--rootfs', type=Path, required=True)
    parser.add_argument('--jobs', type=int)
    parser.add_argument('--resume', action='store_true')
    args = parser.parse_args()
    out = args.output.resolve()
    root = args.rootfs.resolve()
    if not out.is_relative_to(ROOT / 'build') or out.is_relative_to(root):
        parser.error('Use a build output directory outside the target rootfs')
    try:
        build_arch_package.build(root, recipe(out / 'recipe'), out / 'packages',
                                 jobs=args.jobs, resume=args.resume, check=True, install=False)
    except (ValueError, OSError, subprocess.SubprocessError) as error:
        parser.exit(2, str(error) + '\n')


if __name__ == '__main__':
    main()
