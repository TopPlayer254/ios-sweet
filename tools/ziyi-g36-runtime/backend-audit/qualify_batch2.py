"""Actual second full-build paths and kernel; synthetic object capture fixture.

Original missing object capture prevents real object qualification here.
"""
from pathlib import Path
import argparse,json,subprocess,sys,tempfile
import audit_ci as a
import macho_exec
from capture_objects import capture

def main():
    p=argparse.ArgumentParser();p.add_argument('--ci',type=Path,required=True);p.add_argument('--out',type=Path,required=True);args=p.parse_args()
    log=args.ci/'ziyi-u1-evidence/g36-full-build.log';kernel=args.ci/'xnu-kernel/kernel.development.sweet'
    pins=a.P/'pins.json';units=json.loads(pins.read_bytes())['translationUnits'];text=log.read_text(errors='replace')
    commands=a.compile_commands(text,units);layout=a.object_layout(text,units)
    raw=kernel.read_bytes();witnesses,edges,sqe,incoming=a.linked_checks(raw,macho_exec.text_symbols(raw))
    with tempfile.TemporaryDirectory()as d:
        root=Path(d)/'xnu.obj';objects=root/layout['relativeDirectory'];objects.mkdir(parents=True)
        for unit,v in commands.items():(objects/Path(v['object']).name).write_bytes(('SYNTHETIC OBJECT DISCOVERY FIXTURE ONLY '+unit).encode())
        # Every file occupies the exact directory emitted by the genuine build log.
        captured=capture(root,log,pins,Path(d)/'captured')
        a.require(len(captured['objects'])==8,'Collector did not retain all eight fixture objects')
        for unit,v in commands.items():
            source=a.resolve_object(root,v,layout);saved=Path(d)/'captured'/layout['relativeDirectory']/source.name
            a.require(source.read_bytes()==saved.read_bytes(),'Collector fixture readback differs')
            a.require(a.resolve_object(Path(d)/'captured',v,layout)==saved,'Auditor and collector use different object roots')
        # The previous faulty parent filter must refuse these actual-path fixtures.
        a.require(not any(p.parent.name=='iokit'for p in root.rglob('ZiyiRuntimeCore.o')),'Historical path refusal not reproduced')
    args.out.mkdir(parents=True,exist_ok=False)
    tests=subprocess.run([sys.executable,str(a.P/'test_audit.py')],capture_output=True,text=True);(args.out/'regressions.log').write_text(tests.stdout+tests.stderr);a.require(tests.returncode==0,tests.stdout+tests.stderr)
    r=dict(result='G36_AUDITOR_V3_ACTUAL_BATCH2_PATH_AND_LINK_CHECKS_PASS',auditorGeneration=3,
           originalRun=47316267604,originalCommit='0cc745a1ecadb76286a085decdfe2004571b77fb',originalRunConclusion='failure',
           buildLogSHA256=a.sha(log.read_bytes()),kernelSHA256=a.sha(raw),objectLayout=layout,
           compileInvocations=commands,linkedWitnesses=witnesses,actualCalls=edges,sqeSequenceOffsets=sqe,incomingCalls=incoming,
           collectorActualPathFixture=True,fixtureObjectCount=8,fixtureObjectsSynthetic=True,
           originalObjectHashesQualified=False,fullKernelQualificationClaimed=False,phoneOperated=False,
           helpers={p.name:a.sha(p.read_bytes())for p in a.P.iterdir()if p.is_file()})
    (args.out/'audit.json').write_text(json.dumps(r,indent=2)+'\n');print(r['result'])
if __name__=='__main__':main()
