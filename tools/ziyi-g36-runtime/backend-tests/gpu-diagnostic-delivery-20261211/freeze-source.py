"""Freeze only this new source directory; never amend prior evidence."""
from pathlib import Path
import hashlib,json

P=Path(__file__).resolve().parent
names=['pack.py','test-host.py','README.md','freeze-source.py']
rows=[dict(path=name,bytes=(P/name).stat().st_size,sha256=hashlib.sha256((P/name).read_bytes()).hexdigest()) for name in names]
out=P/'source-manifest.json'
assert not out.exists(),'Source manifest is create-only'
out.write_text(json.dumps(dict(result='G37_DIAGNOSTIC_DELIVERY_SOURCE_FROZEN',files=rows,
    predecessor='../gpu-g36-delivery-20261203/pack.py',predecessorModified=False,
    phoneOperated=False,HFSWrites=False,nativeQualification=False,codeSignatureQualification=False),indent=2)+'\n',encoding='utf-8')
print(out)
