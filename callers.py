"""Find candidate call sites in local ReXGlue output without exporting game code."""
import collections
import pathlib
import re
import sys

definition = re.compile(r'^\s*(?:extern "C"\s+)?(?:(?:REX_EXTERN|REX_FUNC|REX_FUNC_IMPL|REX_IMPL|REX_DEFINE_FUNC|PPC_FUNC_IMPL|DEFINE_REX_FUNC)\s*\(\s*(\w+)\s*\)|void\s+(\w+)\s*\([^;]*\))\s*\{?\s*$')
call = re.compile(r'\b(\w+)\s*\(\s*ctx\s*,\s*base\s*\)')
interest = re.compile(r'^(?:NetDll_|Xam(?:User|Session|Notify|ShowSignin|Live|Party)|XSession|XMsg|XNotify|XNet|XSocket)|(?:eanation|multiplayer|remoteskater|freeskate)', re.I)
literal = re.compile(r'"(?:\\.|[^"\\])*"|//[^\n]*|/\*.*?\*/', re.S)

def clean(name):
    return name.removeprefix('__imp__')

def analyze(root):
    parents = collections.defaultdict(set)
    hits = []
    count = 0
    for path in sorted(root.rglob('*')):
        if path.suffix not in ('.cc', '.cpp', '.cxx'):
            continue
        owner = None
        source = path.read_text(encoding='utf-8', errors='replace')
        source = literal.sub(lambda m: ' ' + '\n' * m[0].count('\n'), source)
        for line_no, line in enumerate(source.splitlines(), 1):
            match = definition.match(line)
            if match:
                owner = clean(match[1] or match[2])
                count += 1
                continue
            if line.startswith('}'):
                owner = None
            if not owner:
                continue
            for target in map(clean, call.findall(line)):
                if target == owner:
                    continue
                if interest.search(target):
                    hits.append((target, owner, path.name, line_no))
                if target.startswith('sub_') or interest.search(target):
                    parents[target].add(owner)
    return count, [(*hit, ','.join(sorted(parents[hit[1]]))) for hit in hits]

if __name__ == '__main__':
    if len(sys.argv) != 2:
        raise SystemExit('Usage: python callers.py skate2/generated/default')
    count, rows = analyze(pathlib.Path(sys.argv[1]))
    print(f'{count} recognized definitions, {len(rows)} candidate calls', file=sys.stderr)
    if not rows:
        raise SystemExit('No matches. Check source path and generator syntax. Indirect calls are unresolved.')
    print('target\tcaller\tfile\tline\tpossible_parents')
    for row in sorted(rows):
        print(*row, sep='\t')
