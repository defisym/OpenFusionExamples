"""Set up StringSplitter's C++ source and shared framework in an exported application."""
import argparse
import hashlib
from pathlib import Path
import sys

sys.path.append(str(Path(__file__).resolve().parents[1]/'Tools'))
from xcode_project import Project, render, version, words


def configure(bundle, target=None, dry_run=False):
    bundle = Path(bundle).resolve()
    if bundle.suffix != '.xcodeproj':
        bundle, = bundle.glob('*.xcodeproj')
    root = bundle.parent
    unit = 'Classes/Extensions/CRunStringSplitter.mm'
    framework = 'Frameworks/OFEEncryption.xcframework'
    for name in (unit, framework+'/Info.plist', 'OFEStringSplitter/_DeLib/Split.cpp'):
        if not (root/name).is_file():
            raise ValueError('Missing export file '+name)
    path = bundle/'project.pbxproj'
    text = path.read_text(encoding='utf-8-sig')
    project = Project(text)
    objects = {k:project.plain(k) for k in project.objects}
    apps = [(k,v) for k,v in objects.items() if v.get('productType') == 'com.apple.product-type.application'
            and (not target or target == v.get('name'))]
    if len(apps) != 1:
        raise ValueError('Specify a single app with --target')
    app_id, app = apps[0]

    def add(label, **obj):
        key = hashlib.sha256(('SSPL '+app_id+' '+label).encode()).hexdigest()[:24].upper()
        if key in objects:
            raise ValueError('Duplicate project identifier '+key)
        objects[key] = obj
        return key

    def phases(kind):
        return [objects[k] for k in app['buildPhases'] if objects[k]['isa']=='PBX'+kind+'BuildPhase']

    def attach(kind, name, file_type):
        phase, = phases(kind)
        for key in phase.get('files', []):
            entry = objects[key]
            ref = objects.get(entry.get('fileRef'), {})
            if ref.get('path') == name or (name == unit and ref.get('path') == Path(name).name):
                return entry
        ref = next((k for k,v in objects.items() if v.get('isa')=='PBXFileReference' and v.get('path')==name), None)
        if not ref:
            ref = add(kind, isa='PBXFileReference', lastKnownFileType=file_type, path=name, sourceTree='SOURCE_ROOT')
            main = objects[objects[project.root.value['rootObject'].value]['mainGroup']]
            main.setdefault('children', []).append(ref)
        key = add(kind+'-build', isa='PBXBuildFile', fileRef=ref)
        phase.setdefault('files', []).append(key)
        return objects[key]

    source = attach('Sources',unit,'sourcecode.cpp.objcpp')
    settings = source.setdefault('settings', {})
    flags = settings.get('COMPILER_FLAGS','')
    for flag in ('-std=c++20','-fno-objc-arc','-fexceptions','-fobjc-exceptions',
                 '-I"$(SRCROOT)/Classes/Extensions"', '-I"$(SRCROOT)/OFEStringSplitter/_DeLib"', '-I"$(SRCROOT)/OFEStringSplitter/_3rdLib"',
                 '-I"$(SRCROOT)/OFEStringSplitter/_3rdLib/Boost"'):
        if flag not in flags:
            flags = (flags+' '+flag).strip()
    settings['COMPILER_FLAGS'] = flags
    ref = attach('Frameworks', framework, 'wrapper.xcframework')['fileRef']
    embed = [objects[k] for phase in phases('CopyFiles') if str(phase.get('dstSubfolderSpec')) == '10'
             for k in phase.get('files', []) if objects[k].get('fileRef') == ref]
    if len(embed)>1:
        raise ValueError('OFEEncryption embedded more than once')
    if not embed:
        key = add('embed',isa='PBXBuildFile', fileRef=ref)
        app['buildPhases'].append(add('copy',isa='PBXCopyFilesBuildPhase', dstPath='', dstSubfolderSpec='10',
                                    name='Embed shared OFEEncryption', files=[key],
                                    buildActionMask='2147483647',runOnlyForDeploymentPostprocessing='0'))
        embed = [objects[key]]
    attributes = embed[0].setdefault('settings',{}).setdefault('ATTRIBUTES',[])
    for flag in ('CodeSignOnCopy','RemoveHeadersOnCopy'):
        if flag not in attributes:
            attributes.append(flag)
    project_config = objects[project.root.value['rootObject'].value]['buildConfigurationList']
    for key in objects[app['buildConfigurationList']]['buildConfigurations']:
        cfg = objects[key]
        build = cfg['buildSettings']
        floors = [objects[k]['buildSettings'].get('IPHONEOS_DEPLOYMENT_TARGET','17.0')
                  for k in objects[project_config]['buildConfigurations'] if objects[k]['name']==cfg['name']]
        build['IPHONEOS_DEPLOYMENT_TARGET'] = max(['17.0', build.get('IPHONEOS_DEPLOYMENT_TARGET','17.0'), *floors],key=version)
        for setting, extra in [('OTHER_LDFLAGS',['-lc++','-liconv']), ('LD_RUNPATH_SEARCH_PATHS',['@executable_path/Frameworks'])]:
            for name in [setting]+[s for s in build if s.startswith(setting+'[')]:
                value = words(build.get(name))
                for flag in ['$(inherited)',*extra]:
                    if flag not in value:
                        value.append(flag)
                build[name]=value

    edits = []
    for key,node in project.objects.items():
        if project.plain(key) != objects[key]:
            edits.append((node.start,node.end,render(objects[key],2)))
    at = project.root.value['objects'].end-1
    edits.append((at,at,''.join(k+' = '+render(v,2)+';\n' for k,v in objects.items() if k not in project.objects)))
    changed=text
    for start,end,value in sorted(edits,reverse=True):
        changed=changed[:start]+value+changed[end:]
    Project(changed)
    if changed!=text and not dry_run:
        path.write_text(changed,encoding='utf-8')
    return changed!=text


if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('project')
    parser.add_argument('--target')
    parser.add_argument('--dry-run',action='store_true')
    args=parser.parse_args()
    print('Project changes:',configure(args.project,args.target,args.dry_run))
