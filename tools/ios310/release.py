"""Produce the ad-hoc native iPhone + iPad build. No personal signing inputs."""
import argparse
import datetime
import hashlib
import json
import os
from pathlib import Path
import plistlib
import re
import shutil
import subprocess
import tempfile
import zipfile
from build import extract, text_digest, local_boot, IPA_SHA256, RAM_CAP
from engine.build_local import component

ROOT=Path(__file__).resolve().parents[2]
APP_ID="com.wzm.recomp.ios"
VERSION=ROOT/'ios-version.txt'
def version_id():
    ver,build=VERSION.read_text().split()
    if not re.fullmatch(r'\d+\.\d+(?:\.\d+)?',ver) or not build.isdecimal():
        raise ValueError("Invalid release number")
    return ver,build

def digest(file):
    with file.open("rb") as f:
        return hashlib.file_digest(f,"sha256").hexdigest()

def run(args):
    return subprocess.run(args,check=True,stdout=subprocess.PIPE,stderr=subprocess.PIPE).stdout

def anonymize(app):
    for p in [app]+list((app/"Frameworks").glob("*.framework")):
        for rel in ("embedded.mobileprovision","embedded.provisionprofile"):
            if (p/rel).is_file(): (p/rel).unlink()
        if (p/'_CodeSignature').is_dir(): shutil.rmtree(p/'_CodeSignature')
    for p in sorted((app/'Frameworks').glob('*.framework'))+[app]:
        # Preserve the capability request for re-signers. Never ship a team identity.
        flags=['--entitlements',Path(__file__).with_name('Memory.entitlements'),'--generate-entitlement-der'] if p==app else []
        run(['codesign','--force','--sign','-','--timestamp=none',*flags,p])
        details=subprocess.run(['codesign','-dvvv',p],check=True,capture_output=True).stderr
        if b'Signature=adhoc' not in details or b'TeamIdentifier=not set' not in details:
            raise ValueError('Unexpected signing data: '+p.name)
        raw=run(['codesign','-d','--entitlements',':-',p])
        if (plistlib.loads(raw) if raw else {}) != ({RAM_CAP:True} if p==app else {}):
            raise ValueError('Unexpected development entitlements: '+p.name)
    run(['codesign','--verify','--strict','--deep',app])

def release(input_ipa,stage,resources,directory):
    ver,build=version_id()
    out=directory/f'WZM 离线 v{ver} 通用版.ipa'
    if out.exists(): raise FileExistsError(out)
    stage.mkdir(mode=0o700,parents=True,exist_ok=False)
    print('Checking iOS 3.10.0 source',flush=True)
    app,info=extract(input_ipa,stage)
    files=[app/"game"]+[p/p.stem for p in sorted((app/'Frameworks').glob('*.framework'))]
    if len(files)!=5 or sorted(info['UIDeviceFamily'])!=[1,2]:raise ValueError('Source changed')
    for f in files:f.chmod(0o755)
    original={str(f.relative_to(app)):text_digest(f) for f in files}
    for k in ['AppIdentifierPrefix','ApplicationIdentifierPrefix','CFBundleURLTypes','NSAdvertisingAttributionReportEndpoint']:
        info.pop(k,None)
    info.update(CFBundleIdentifier=APP_ID,CFBundleName="WZM",CFBundleDisplayName="WZM 离线",
                WZMPortVersion=ver,WZMEngineVersion="3.10.0",WZMEngineBuild="202409120",
                UIFileSharingEnabled=True,LSSupportsOpeningDocumentsInPlace=True,
                CADisableMinimumFrameDurationOnPhone=True)
    local_boot(app)
    meta=app/'Info.plist'
    meta.write_bytes(plistlib.dumps(info,fmt=plistlib.FMT_BINARY))
    module=component(app,catalog=resources)
    info.update(CFBundleShortVersionString=ver,CFBundleVersion=build)
    meta.write_bytes(plistlib.dumps(info,fmt=plistlib.FMT_BINARY))
    anonymize(app)
    if original!={str(f.relative_to(app)):text_digest(f) for f in files}:
        raise ValueError("Code mismatch")
    lp=app/'Frameworks/LocalPlay.framework/LocalPlay'
    for b in (b'SceneStudy.preview',b'LocalPlay.preview',b'LP_MENU_QA',b'WZMPlayPreview',b'WZMPcHub',b'/Users/',b'/Volumes/',
              b'QA paired',b'QA tiles',b'qaStarted',b'QA-context',b'qaEvidence',b'QA-reward',b'QA-packs',b'buildChallenge'):
        if b in lp.read_bytes(): raise ValueError('Unexpected internal build marker '+str(b))
    report=dict(version=ver,build=build,bundle=APP_ID,engine='3.10.0',source_sha256=IPA_SHA256,devices=info['UIDeviceFamily'],
                app_signed='adhoc',requested_capabilities=[RAM_CAP],profile=False,original_text=original,local_text=text_digest(lp))
    (stage/'staging.json').write_text(json.dumps(report,indent=2)+'\n')
    print("Native universal staging verified",flush=True)
    directory.mkdir(parents=True,exist_ok=True)
    temp=stage/'archive.ipa'
    with zipfile.ZipFile(temp,'x',zipfile.ZIP_DEFLATED,compresslevel=1,allowZip64=True) as archive:
        for p in sorted(app.rglob('*')):
            rel=p.relative_to(app)
            if (p.is_symlink() or p.suffix.lower() in ('.mobileprovision','.p12','.key','.pem','.so','.apk','.ips','.log','.preview')
                    or p.name in ('embedded.provisionprofile','LocalPlay.test','.DS_Store','iTunesMetadata.plist')):
                raise ValueError('Unexpected file: '+str(rel))
            if p.is_file() or (p.is_dir() and not any(p.iterdir())):
                archive.write(p,'Payload/game.app/'+rel.as_posix())
    print("Checking IPA contents and archive CRC",flush=True)
    with zipfile.ZipFile(temp) as archive:
        names=archive.namelist()
        if len(set(names))!=len(names) or archive.testzip() is not None:raise ValueError('Archive error')
        for rel in ['Info.plist','game','Frameworks/LocalPlay.framework/LocalPlay']:
            if hashlib.sha256(archive.read('Payload/game.app/'+rel)).hexdigest()!=digest(app/rel):
                raise ValueError('Mismatch: '+rel)
        report['count']=len(names)
    report.update(sha256=digest(temp),bytes=temp.stat().st_size)
    (stage/'verification.json').write_text(json.dumps(report,indent=2)+'\n')
    temp.chmod(0o644)
    os.link(temp,out)
    temp.unlink()
    print(out,report['sha256'],flush=True)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for name in ['input_ipa','stage','resources','directory']:p.add_argument(name,type=Path)
    args=p.parse_args()
    release(**vars(args))
