#!/usr/bin/env python3
"""check-opt.py compile_commands.json OPT FILE...: fail unless every source
of the Zephyr app target (CMakeFiles/app.dir) is compiled with each flag of
OPT, and with OPT's last -O as the last -O on its line, so a flag the build
overrides later on the line is caught. Each FILE must be one of the app's
sources."""
import json, shlex, sys

db, opt, files = sys.argv[1], sys.argv[2], sys.argv[3:]
flags = shlex.split(opt)
if not flags:
    sys.exit('check-opt: empty OPT')
want_o = [f for f in flags if f.startswith('-O')]
app = 0
seen = set()
for e in json.load(open(db)):
    args = shlex.split(e['command']) if 'command' in e else e['arguments']
    if not any('CMakeFiles/app.dir/' in a for a in args):
        continue
    app += 1
    name = e['file']
    missing = [f for f in flags if f not in args]
    if missing:
        sys.exit(f'check-opt: {name} lacks {missing}')
    if want_o:
        got = [a for a in args if a.startswith('-O')]
        if got[-1] != want_o[-1]:
            sys.exit(f'check-opt: {name} builds with {got}, last is not {want_o[-1]}')
    seen.update(f for f in files if name.endswith('/' + f))
if not app:
    sys.exit(f'check-opt: no app sources in {db}')
if set(files) - seen:
    sys.exit(f'check-opt: not app sources in {db}: {sorted(set(files) - seen)}')
print(f'check-opt: {app} app sources built with {" ".join(flags)}')
