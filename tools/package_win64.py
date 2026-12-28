"""Build a portable DX12 x64 ZIP from the UE staging directory and the release launchers."""
import argparse
import hashlib
import json
import re
import subprocess
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

LAUNCHERS = ('Play-PGR', 'Play-PGR-Full', 'Play-Routes', 'Play-Stats', 'Play-Targets',
             'Play-Nanami')
# Preserve the previous release's entry points without maintaining duplicate scripts.
ALIASES = {'Play-ExbTraining': 'Play-PGR', 'Play-Gardener': 'Play-Nanami',
           'Play-Nanami-Audio': 'Play-Nanami'}


def digest(path):
    with path.open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def excluded(path):
    # Match only known staging extras. Never drop the D3D12 runtime or x64 installer.
    if path.startswith('Manifest_') or path.endswith('.pdb') or '/GPUDumpViewer/' in path:
        return 'diagnostics'
    if path == 'Engine/Extras/Redist/en-us/vc_redist.arm64.exe':
        return 'ARM64 bootstrap installer'
    if path.startswith('Engine/Binaries/ThirdParty/Vulkan/Win64/VkLayer_'):
        return 'Vulkan layers'
    return None


def repack_ufs(archive, tool, work):
    """Rebuild only the loose-file pak. IOStore streaming blocks stay untouched."""
    work.mkdir()
    if archive.with_suffix('.sig').exists():
        raise ValueError('This profile requires an unsigned development pak')

    def run(name, *args):
        log = work / (name + '.log')
        with log.open('wb') as stream:
            subprocess.run([tool, *args, '-unattended'], check=True, stdout=stream,
                           stderr=subprocess.STDOUT, cwd=work)
        return log.read_text(encoding='utf-8-sig', errors='replace')

    def read_pak(path, phase):
        listing = run(phase + '-list', path, '-List')
        if 'with mount point "../../../"' not in listing:
            raise ValueError('Unexpected mount point')
        entries = re.findall(r'"([^"]+)" offset: \d+, size: \d+ bytes, sha1: \w+, compression: (\w+)\.', listing)
        count = re.search(r'(\d+) files \(\d+ bytes\)', listing)
        if not entries or not count or int(count[1]) != len(entries):
            raise ValueError('Incomplete UnrealPak listing')
        for file, _ in entries:
            if (not file.startswith(('Engine/', 'PGRCombat/')) or '\\' in file
                    or ':' in file or '..' in file.split('/')):
                raise ValueError(file)
        folder = work / phase
        run(phase + '-extract', path, '-Extract', folder)
        manifest = {n: digest(folder / n) for n, _ in entries}
        if len(manifest) != len(entries):
            raise ValueError('Duplicate filenames')
        return entries, manifest

    entries, original = read_pak(archive, 'original')
    response = work / 'sources.txt'
    with response.open('w', encoding='utf-8') as f:
        for name, method in entries:
            # Preserve the compression decision for other files. All effects
            # can be read in full, unlike the streaming assets in .ucas.
            effect = '/Startrail/VFX/Data/' in name and name.endswith(('.pgrfx', '.png'))
            option = ' -compress' if method != 'None' or effect else ''
            f.write(f'"{work / "original" / name}" "../../../{name}"{option}\n')
    result = work / archive.name
    run('pack', result, '-create=' + str(response), '-patchpaddingalign=2048',
        '-compressionformats=Oodle', '-compressmethod=Leviathan', '-compresslevel=7',
        '-compressionblocksize=2048KB', '-platform=Windows')
    run('validate', result, '-Test')
    _, after = read_pak(result, 'rebuilt')
    if after != original:
        raise ValueError('UFS file list or extracted bytes changed')
    if result.stat().st_size >= archive.stat().st_size:
        raise ValueError('No reduction in pak size')
    (work / 'verified.json').write_text(json.dumps(original, indent=2), encoding='utf-8')
    return result


def package(staged, launchers, output, unrealpak=None):
    if output.exists():
        raise FileExistsError(output)
    files, omitted = {}, {}
    for source in sorted(staged.rglob('*')):
        if not source.is_file():
            continue
        name = source.relative_to(staged).as_posix()
        reason = excluded(name)
        if reason:
            omitted[name] = reason
            continue
        if 'Saved/' in name or not (name.startswith(('Engine/', 'PGRCombat/')) or
                                    name in ('PGRCombat.exe', 'NOTICES.txt')):
            raise ValueError(f'Unexpected staging file {name}')
        files[name] = source
    for name in ['README-START.txt'] + [x + '.cmd' for x in LAUNCHERS]:
        source = launchers / name
        if name.endswith('.cmd') and b'-d3d12' not in source.read_bytes().lower():
            raise ValueError(f'Expected a D3D12 launcher in {source}')
        files[name] = source
    for alias, original in ALIASES.items():
        files[alias + '.cmd'] = files[original + '.cmd']
    for name in ['PGRCombat.exe', 'Engine/Extras/Redist/en-us/vc_redist.x64.exe',
                 'PGRCombat/Content/Paks/PGRCombat-Windows.ucas',
                 'PGRCombat/Content/Paks/PGRCombat-Windows.utoc',
                 'PGRCombat/Content/Paks/PGRCombat-Windows.pak']:
        if name not in files:
            raise ValueError(f'Missing {name}')
    if not any(n.startswith('PGRCombat/Binaries/Win64/PGRCombat') and n.endswith('.exe') for n in files):
        raise ValueError('Missing game executable')
    if len(set(n.casefold() for n in files)) != len(files):
        raise ValueError('Case-insensitive name collision')
    output.mkdir(parents=True)
    dst = output / 'PGRCombat-Nanami-Win64-Full.zip'
    if unrealpak is not None:
        key = 'PGRCombat/Content/Paks/PGRCombat-Windows.pak'
        files[key] = repack_ufs(files[key].resolve(), unrealpak.resolve(), output.resolve() / 'details')
    # The pinned Puerts install includes the project's license, while the
    # bundled QuickJS implementation carries its notice in the source header.
    plugin = Path(__file__).resolve().parents[1] / 'Plugins' / 'Puerts'
    files['Licenses/Puerts.txt'] = plugin / 'LICENSE'
    quickjs = plugin / 'Source/PapiQuickjs/Private/quickjs/quickjs.c'
    header, end, _ = quickjs.read_text(encoding='utf-8-sig').partition('*/')
    if not end or 'Permission is hereby granted' not in header or 'QuickJS' not in header:
        raise ValueError('Unexpected QuickJS license header')
    notice = output / 'QuickJS.txt'
    notice.write_text(header + end + '\n', encoding='utf-8')
    files['Licenses/QuickJS.txt'] = notice
    hashes = {k: digest(v) for k, v in files.items()}
    with ZipFile(dst, 'x', ZIP_DEFLATED, compresslevel=9) as z:
        for name, source in files.items():
            z.write(source, name)
    with ZipFile(dst) as z:
        sizes = {x.filename: x.compress_size for x in z.infolist()}
        z.extractall(output / 'Portable')
    for name, value in hashes.items():
        if digest(output / 'Portable' / name) != value:
            raise ValueError(f'ZIP mismatch for {name}')
    receipt = dict(sha=digest(dst), size=dst.stat().st_size, files=hashes,
                   compressed=sizes, excluded=omitted)
    (output / 'receipt.json').write_text(json.dumps(receipt, indent=2), encoding='utf-8')
    print(f"{len(files)} files, {receipt['size']/1048576:.2f} MiB, SHA256 {receipt['sha']}")


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('staged', type=Path, help='Clean Windows staging root')
    cli.add_argument('launchers', type=Path, help='Portable .cmd files and README-START.txt')
    cli.add_argument('output', type=Path, help='New delivery directory')
    cli.add_argument('--unrealpak', type=Path, help='UE 5.8 UnrealPak.exe for lossless UFS recompression')
    args = cli.parse_args()
    package(args.staged, args.launchers, args.output, args.unrealpak)
