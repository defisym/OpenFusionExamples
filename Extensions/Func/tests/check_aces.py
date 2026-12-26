"""Check every platform signature against the Windows edit-time definitions and jump order."""
from pathlib import Path
import re

root = Path(__file__).resolve().parents[1]
windows = (root / 'Main.cpp').read_text()
ids = dict(re.findall(r'#define\s+(\w+)\s+(\d+)', (root / 'FuncIds.h').read_text()))
abi = (root / 'FuncABI.cpp').read_text()
for group, name, prefix in (('conditions', 'Condition', 'CND'), ('actions', 'Action', 'ACT'),
                            ('expressions', 'Expression', 'EXP')):
    rows = [row for row in windows.splitlines() if row.strip().startswith('IDMN_' + prefix.replace('CND','COND'))]
    jumps = re.findall(name + r'_\w+', windows.split(name + 'Jumps[]')[1].split('};')[0])
    signatures = re.findall(r'"(\w+)"', abi.split(group+'[] = {')[1].split('};')[0])
    assert len(rows) == len(jumps) == len(signatures) == int(ids[prefix+'_LAST']), group
    for i, row in enumerate(rows):
        cells = [cell.strip() for cell in row.split(',')]
        assert int(ids[cells[2]]) == i
        result = 's' if 'EXPFLAG_STRING' in cells[3] else {'CND':'b','ACT':'v','EXP':'n'}[prefix]
        inputs = ''.join({'PARAM_EXPSTRING':'s', 'EXPPARAM_STRING':'s', 'PARAM_OBJECT':'o',
                          'PARAM_EXPRESSION':'i','EXPPARAM_LONG':'i'}[v] for v in cells[5:5+int(cells[4])])
        # Fusion uses the same edit-time type for integer and float parameters.
        if group == 'actions' and i in (10, 11, 12, 13, 14, 17):
            inputs = inputs[:-1] + 'f'
        if group == 'expressions':
            if i == 9:
                inputs = 'iff'
            if i in (20, 26, 27, 28, 29):
                inputs = 'ff'
        assert signatures[i] == result + inputs, (group, i, row)
        body = windows.split('DLLExport '+jumps[i]+'(')[1].split('\n}')[0]
        if 'Func::' in body and 'Func::Choose' not in body:
            assert cells[2] in body, (group, i, jumps[i])
    print(f'{len(rows)} {group} verified')
