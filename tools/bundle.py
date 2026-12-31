"""Create a versioned AMR and an offline bundle after test/verify.py."""
from pathlib import Path
import hashlib, json, zipfile
root = Path(__file__).resolve().parents[1]
out = root/'out'
version = json.loads((root/'ui/package.json').read_text('utf8'))['version']
package = (out/'PenBench.amr').read_bytes()
name = f'PenBench-{version}'
digest = hashlib.sha256(package).hexdigest()
with zipfile.ZipFile(out/'PenBench.amr') as z:
    if json.loads(z.read('manifest.json'))['version'] != version:
        raise ValueError('Rebuild before bundling')
guide = (root/'tools/guide.html').read_text('utf8')
for key, value in [('VERSION',version),('SIZE',str(len(package))),('SHA256',digest)]:
    guide = guide.replace('{{'+key+'}}', value)
(out/(name+'.amr')).write_bytes(package)
manual=f'极速跑分-{version}-压测与选频.html'
(out/manual).write_text(guide,'utf8',newline='\n')
with zipfile.ZipFile(out/(name+'.zip'),'w',zipfile.ZIP_DEFLATED) as z:
    z.writestr(name+'.amr',package)
    z.writestr(manual,guide.encode('utf8'))
print(name,digest)
