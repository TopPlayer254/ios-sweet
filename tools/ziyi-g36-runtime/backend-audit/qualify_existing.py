"""Read-only independent checks of the genuine failed-run compile log/kernel.

This never substitutes for unavailable object artifacts or a successful CI.
"""
from pathlib import Path
import argparse,importlib.util,json,subprocess,sys
import audit_ci as a
import macho_exec

def main():
    p=argparse.ArgumentParser();p.add_argument('--ci',type=Path,required=True);p.add_argument('--out',type=Path,required=True);args=p.parse_args()
    root=args.ci;log=root/'ziyi-u1-evidence/g36-full-build.log';kernel=root/'xnu-kernel/kernel.development.sweet'
    data=kernel.read_bytes();a.require(a.sha(data)=='b122289988b4b8af264083550a95c1d03e18e46fcf5fa18edcdfc77dc82708c0','Wrong existing full CI kernel')
    units=json.loads((a.P/'pins.json').read_bytes())['translationUnits'];text=log.read_text(errors='replace')
    commands=a.compile_commands(text,units);parsed=macho_exec.text_symbols(data);witnesses,edges,sqe,incoming=a.linked_checks(data,parsed)
    oldpath=a.P.parent/'full-ci-audit/audit_ci.py';spec=importlib.util.spec_from_file_location('g36_auditor_generation1',oldpath);old=importlib.util.module_from_spec(spec);spec.loader.exec_module(old)
    try:old.compile_commands(text,units)
    except ValueError as e:
        originalRefusal=str(e);a.require('Incomplete compile command' in originalRefusal,'Unexpected historical refusal')
    else:raise ValueError('Original generation unexpectedly accepted the actual log')
    args.out.mkdir(parents=True,exist_ok=False)
    tests=subprocess.run([sys.executable,str(a.P/'test_audit.py')],capture_output=True,text=True)
    (args.out/'regressions.log').write_text(tests.stdout+tests.stderr);a.require(tests.returncode==0,tests.stdout+tests.stderr)
    result=dict(result='G36_EXISTING_COMPILE_LOG_AND_KERNEL_LINKED_CHECKS_PASS',auditorGeneration=2,
                originalCommit='2fdc3d20af74db809383deab14f6aacb35bc69d4',originalRun=47312502450,
                originalRunConclusion='failure',originalAuditorRefusal=originalRefusal,
                kernelSHA256=a.sha(data),buildLogSHA256=a.sha(log.read_bytes()),
                commands=commands,linkedWitnesses=witnesses,actualCalls=edges,sqeSequenceOffsets=sqe,incomingCalls=incoming,
                genuineCompileInvocations=8,implicitCOutputs=3,explicitCppOutputs=5,
                objectsUploaded=False,objectHashesQualified=False,fullKernelQualificationClaimed=False,
                nativeExecution=False,hardwareQualified=False,MetalPublished=False,phoneOperated=False,
                helpers={p.name:a.sha(p.read_bytes())for p in a.P.iterdir()if p.is_file()})
    (args.out/'audit.json').write_text(json.dumps(result,indent=2)+'\n');print(result['result'])
if __name__=='__main__':main()
