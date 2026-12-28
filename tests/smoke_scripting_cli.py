#!/usr/bin/env python3
import json
import subprocess
import sys
import tempfile
from pathlib import Path
with tempfile.TemporaryDirectory(prefix='time-script-cli-') as temporary:
    root=Path(temporary);rom=root/'empty.rom';rom.write_bytes(bytes(32768))
    for core in ['gameboy','gamegear','nes']:
        address, name, value = 0xc000, 'BC', 1234
        if core=='nes':
            address, name, value = 0x0200, 'S', 123
            rom=root/'empty.nes'
            rom.write_bytes(b'NES\x1a\x02'+bytes(11)+bytes(32764)+b'\x00\x80\x00\x80')
        source=root/'script.json';source.write_text(json.dumps({'schemaVersion':1,'core':core,'actions':[{'operation':'write','address':address,'value':85},{'operation':'register','name':name,'value':value},{'operation':'report','text':'done'}]}))
        command=[sys.argv[1],'--core',core,'--rom',str(rom),'--source',str(source)]
        denied=subprocess.run(command,capture_output=True,text=True,timeout=20)
        assert denied.returncode==1 and not json.loads(denied.stdout)['ok']
        accepted=subprocess.run(command+['--allow-ram','--allow-registers'],capture_output=True,text=True,timeout=20)
        assert accepted.returncode==0,accepted.stdout+accepted.stderr
        result=json.loads(accepted.stdout);assert result['ok'] and result['memory'][0]==85 and result['memoryBase']==address and result['registers'][1]==value and result['report']=='done'
        source.write_text(json.dumps({'schemaVersion':1,'core':core,'actions':[{'operation':'write','address':address,'value':85},{'operation':'write','address':32768,'value':1}]}))
        rejected=subprocess.run(command+['--allow-ram'],capture_output=True,text=True,timeout=20)
        assert rejected.returncode==1 and not json.loads(rejected.stdout)['ok']
print('three-core scripting file automation and explicit permissions passed')
