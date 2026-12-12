"""Negative integration test for compile_current using a disposable DANGER ZONE copy."""
import json
import os
from pathlib import Path
import subprocess
import tempfile
import uuid
import xml.etree.ElementTree as ET

import toolkit
from bench_visible import digest
from bench_playback import worker_identity


def run():
    if not toolkit.local_sdk():
        raise RuntimeError("Prepared window toolkit required")
    root=Path(__file__).resolve().parent
    original=root/".work/fixtures/DangerZone.SC2Map"
    before=digest(original)
    directory=root/".work/workflows"/uuid.uuid4().hex
    directory.mkdir(parents=True)
    print(directory,flush=True)
    tool=toolkit.SDK/"bin-release/mpqcli.exe"
    if not tool.is_file():
        tool=toolkit.SDK/"tools/mpqcli/mpqcli.exe"
    os.environ["SC2_NATIVE_BIN"]=str(toolkit.SDK/"bin-release")
    report={"fixture":original.name,"source":before,"expected":"NATIVE_COMPILE_ERRORS"}
    editor=toolkit.WarmEditor()
    with tempfile.TemporaryDirectory(dir=directory) as temp:
        path=Path(temp)/"components"
        path.mkdir()
        negative=Path(temp)/"ScalarDeclarations.SC2Map"
        def mpq(*args):
            subprocess.run([tool,*args],check=True,timeout=180,stdout=subprocess.DEVNULL,
                           creationflags=subprocess.CREATE_NO_WINDOW)
        try:
            mpq("extract",original,"--output",path,"--keep")
            xml=path/"Triggers"
            data=ET.fromstring(xml.read_bytes())
            removed=0
            # Keep all indexed reads. Only declarations on this private copy become scalar.
            for variable in data.findall(".//VariableType"):
                for extent in variable.findall("ArraySize"):
                    variable.remove(extent)
                    removed+=1
            if not removed or not data.findall(".//Array"):
                raise RuntimeError("Expected fixture with array declarations and uses")
            xml.write_bytes(ET.tostring(data,encoding="utf-8",xml_declaration=True))
            mpq("create",path,"--output",negative,"--game","starcraft2")
            report.update(removedDeclarations=removed,negativeSource=digest(negative))
            editor.prepare(negative,"vulkan","Triggers")
            try:
                result=editor.execute(negative,"vulkan","triggers")
            except RuntimeError as error:
                print(str(error)[:250],flush=True)
                # The jobs API may return a failed job. Only native evidence is sufficient.
                result={}
            report["isolation"]=worker_identity(editor,"vulkan")["isolation"]
            evidence=list(editor.session.rglob("conversion.json"))
            if len(evidence)!=1:
                raise RuntimeError("Expected exactly one native conversion report")
            native=json.loads(evidence[0].read_text("utf8"))
            for key in ("nativeGenerationVerified","nativeCompilePassed","compilerErrors",
                        "failureStage","failureKind","status","reusedVerifiedDocument"):
                report[key]=native.get(key)
            step=native.get("steps",{}).get("compile",{})
            report["errorDetected"]=bool(not result.get("verifiedCompilation")
                and native.get("nativeGenerationVerified") is True
                and native.get("failureKind")=="NATIVE_COMPILE_ERRORS"
                and native.get("nativeCompilePassed") is False
                and native.get("compilerErrors",0)>0
                and native.get("compilerErrors")==step.get("compilerErrors"))
            if not report["errorDetected"]:
                raise RuntimeError("Expected native compiler diagnostics were not proven")
        finally:
            editor.close()
            report["sourcePreserved"]=digest(original)==before
            (directory/"result.json").write_text(json.dumps(report,indent=2),"utf8")
            print(json.dumps(report),flush=True)
            if not report["sourcePreserved"]:
                raise RuntimeError("Source changed during run")


if __name__=="__main__":
    run()
