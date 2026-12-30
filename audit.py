"""Report networking references from generated C++ against ReXGlue exports."""
import collections
import pathlib
import re
import sys

symbol = re.compile(rb'\b__imp__((?:NetDll_|XamUser|XamSession|XamNotify|XamShowSignin|XSession|XamLive)\w+)')
export = re.compile(rb'REX_EXPORT(_STUB)?\s*\(\s*__imp__(\w+)')

def scan(root, suffixes):
    for path in sorted(root.rglob('*')):
        if path.suffix in suffixes and path.is_file():
            yield path, path.read_bytes()

def report(game, sdk):
    definitions = {}
    for _, data in scan(sdk / 'src/kernel', {'.cc', '.cpp', '.inc'}):
        for stub, name in export.findall(data):
            definitions[name] = 'stub' if stub else 'export'
    if not definitions:
        raise SystemExit('No kernel exports found. Supply the SDK root.')
    refs = collections.defaultdict(list)
    for path, data in scan(game, {'.cpp', '.cc', '.h', '.hpp', '.inc'}):
        for name in set(symbol.findall(data)):
            refs[name].append(str(path.relative_to(game)))
    if not refs:
        raise SystemExit('No matching references. Check the generated source directory.')
    print('symbol\tSDK\tfiles\tfirst reference')
    for name, files in sorted(refs.items()):
        print(name.decode(), definitions.get(name,'unknown'), len(files), files[0], sep='\t')

if __name__ == '__main__':
    if len(sys.argv)!=3:
        raise SystemExit('Usage: python audit.py GENERATED_DIRECTORY SDK_ROOT')
    report(*map(pathlib.Path, sys.argv[1:]))
