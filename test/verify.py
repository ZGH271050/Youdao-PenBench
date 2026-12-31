"""Integrity and ABI checks for a newly built S6 Pro package."""
from io import BytesIO
from pathlib import Path
from hashlib import md5,sha256
import zipfile, json
from PIL import Image
from elftools.elf.elffile import ELFFile

root=Path(__file__).resolve().parents[1]
meta=json.loads((root/'ui/package.json').read_text(encoding='utf-8'))
path=root/'out/PenBench.amr'
with zipfile.ZipFile(path) as z:
    assert z.testzip() is None
    files={n for n in z.namelist() if not n.endswith('/')}
    assert files=={'assets/pbclock','assets/pbtext','libs/libjsapi_penbench.so','app.js.bin','app_icon.png','manifest.json'}
    m=json.loads(z.read('manifest.json'))
    assert m['appid']==meta['appid']=='8001797697600226'
    assert m['version']==meta['version'] and m['appName']==meta['name']=='极速跑分'
    assert m['quickjs']=={'version':'20200705','bigNum':False}
    assert set(m['cert'])==files-{'manifest.json','app_icon.png'}
    assert Image.open(BytesIO(z.read(m['icon']))).size==(150,150)
    for filename,rec in m['cert'].items():
        data=z.read(filename)
        assert len(data)==rec['size'] and md5(data).hexdigest()==rec['md5']
        if filename=='app.js.bin':
            assert b'penbench' in data
            continue
        assert b'serialno=' not in data and b'/proc/cmdline' not in data
        for marker in (b'Cvitek Cv1826 for Youdao PineApple V0 version', b'cvitek,cv182x-clk',
                       b'/proc/device-tree/compatible', b'4.19.164-tag--g4584812ba2ce-dirty',
                       b'Tue Jan 20 20:10:25 CST 2026'):
            assert marker in data, (filename,marker)
        assert data==(root/'ui'/filename).read_bytes()
        if filename=='assets/pbclock' or filename.endswith('.so'):
            for mhz in [1100,1200,*range(1300,1601,50)]:
                action=('confirmed-'+str(mhz) if mhz>1200 else 'enable' if mhz==1200 else 'full-'+str(mhz))
                assert action.encode()+b'\0' in data, (filename,action)
            for mhz in range(1000,1651,25):
                if mhz!=1100:assert ('full-'+str(mhz)).encode()+b'\0' not in data
                if mhz not in range(1300,1601,50):assert ('confirmed-'+str(mhz)).encode()+b'\0' not in data
            assert b'\x01\x81\x80\x07' in data and b'\x01\x81\x7c\x07' in data
            assert b'confirmed-%d-%dmV' in data
            assert b'simulated boosts' not in data and b'MOCK_CLOCK' not in data
        if filename=='assets/pbclock':
            assert b'/dev/mem\x00' in data and b'pb-restore\0' in data and b'pb-thermal\0' in data
            assert b'reg-virt-consumer.2-dcdc2/min_microvolts\0' in data
            assert b'reg-virt-consumer.2-dcdc2/max_microvolts\0' in data
            assert b'axp2101-dcdc2\n\0' in data and b'n95-' not in data
        else:
            assert b'reg-virt-consumer.2-dcdc2/' not in data
        elf=ELFFile(BytesIO(data))
        assert elf['e_machine']=='EM_ARM' and elf.elfclass==32 and elf.little_endian
        assert elf['e_flags']&0x400, 'hard-float ABI required'
        assert not any((seg['p_flags'] & 3)==3 for seg in elf.iter_segments() if seg['p_type']=='PT_LOAD')
        if filename.endswith('.so'):
            if meta['version'] in ('1.8.2','1.9.0','1.9.1'):
                for label in ('实时温度','保护上限','当前频率','当前电压','/sys/class/thermal/thermal_zone1/temp'):
                    assert label.encode()+b'\0' in data,label
            if meta['version'] in ('1.9.0','1.9.1'):
                for label in ('强化混合','经典浮点','校验 GB/s','整数或内存校验失败，已停止','浮点校验失败，已停止',
                              '电池达到 45°C，已暂停','芯片达到 75°C，已暂停','/sys/class/backlight/backlight/bl_power'):
                    assert label.encode()+b'\0' in data,label
                assert meta['version'].encode() in z.read('app.js.bin')
                if meta['version']=='1.9.1':
                    for label in ('浮点 GFLOPS','点图放大','点图返回'):
                        assert label.encode()+b'\0' in data,label
            assert elf['e_type']=='ET_DYN'
            exports=[s.name for s in elf.get_section_by_name('.dynsym').iter_symbols() if s['st_shndx']!='SHN_UNDEF']
            assert exports==['custom_init_jsapis']
        else:
            assert any(seg['p_type']=='PT_INTERP' and seg.get_interp_name()=='/lib/ld-linux-armhf.so.3'
                       for seg in elf.iter_segments())
    print('OK: S6 Pro AMR / app ID / bytecode / icon / native ABI / content hashes')
    print('SHA256',sha256(path.read_bytes()).hexdigest())


