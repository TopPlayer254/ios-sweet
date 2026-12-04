"""Capture exact objects named by the genuine selected XNU linker filelist.

Run before post-link audits. Capture is evidence preservation, not qualification.
"""
from pathlib import Path
import argparse,json
import audit_ci as a

def capture(root,log,pins,out):
    text=log.read_text(errors='replace');units=json.loads(pins.read_bytes())['translationUnits']
    commands=a.compile_commands(text,units);layout=a.object_layout(text,units)
    out.mkdir(parents=True,exist_ok=False);rows=[]
    for unit,invocation in commands.items():
        path=a.resolve_object(root,invocation,layout);before=path.stat();data=path.read_bytes();after=path.stat()
        a.require((before.st_size,before.st_mtime_ns)==(after.st_size,after.st_mtime_ns),'Object changed during evidence capture')
        target=out/layout['relativeDirectory']/path.name;target.parent.mkdir(parents=True,exist_ok=True)
        with target.open('xb')as f:f.write(data)
        a.require(target.read_bytes()==data,'Captured object readback differs')
        rows.append(dict(source=unit,originalPath=str(path),capturedPath=target.relative_to(out).as_posix(),
                         bytes=len(data),sha256=a.sha(data)))
    result=dict(result='G36_ACTUAL_LINKER_FILELIST_OBJECTS_CAPTURED',objectLayout=layout,objects=rows,
                buildLogSHA256=a.sha(log.read_bytes()),objectCodeQualified=False,fullKernelQualified=False,phoneOperated=False)
    (out/'manifest.json').write_text(json.dumps(result,indent=2)+'\n');return result

def main():
    p=argparse.ArgumentParser();p.add_argument('--objects-root',type=Path,required=True);p.add_argument('--build-log',type=Path,required=True);p.add_argument('--out',type=Path,required=True)
    args=p.parse_args();r=capture(args.objects_root,args.build_log,a.P/'pins.json',args.out);print(r['result'])
if __name__=='__main__':main()
