#!/usr/bin/env python3
#-------------------------------------------------------------------------------------------------
# File:         test_streaming.py
# Description:  Compare streaming assembly with a supplied baseline across source buffer boundaries.
# Owner:        cla / afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
# 26-12-05 | 0.10 | Exercise nested includes, expansions and buffered input | luc
#-------------------------------------------------------------------------------------------------
import subprocess
import sys
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parent.parent
baseline = Path(sys.argv[1]).resolve()
assembler = root / 'build' / 'qr68k'
(root / 'build').mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(prefix='streaming-', dir=root / 'build') as temp:
    work = Path(temp)
    # CR at the end of one source block, with LF in the next block.
    (work / 'main.a').write_bytes(
        b'*' + b'x' * 4094 + b'\r\n'
        b'         psect stream,0,0,1,0,0\r\n'
        b'         use "one.a"\r\n'
        b'         rept 800\r\n'
        b'         dc.b 1,2,3,4\r\n'
        b'         endr\r\n'
        b'         ends\r\n'
    )
    (work / 'one.a').write_text('         use "two.a"\n         dc.b 6\n')
    (work / 'two.a').write_text('         dc.b 7\n')
    outputs = []
    for index, executable in enumerate((baseline, assembler)):
        output = work / f'{index}.r'
        result = subprocess.run(
            [str(executable), '-fdate=126,11,30,0,0,0', str(work / 'main.a'), str(output)],
            capture_output=True, text=True,
        )
        if result.returncode:
            raise SystemExit(f'{executable}: {result.stdout}{result.stderr}')
        outputs.append(output.read_bytes())
    if outputs[0] != outputs[1]:
        raise SystemExit('streamed ROF differs from baseline')
print('streaming regression: nested includes, CRLF boundary and large expansion match')
