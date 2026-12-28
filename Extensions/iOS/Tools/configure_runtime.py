#!/usr/bin/env python3
"""Idempotently link an extension and embed one common encryption framework in an iOS export."""
import argparse
import difflib
import hashlib
from pathlib import Path
import plistlib
import shutil
import sys
import xml.etree.ElementTree as ET

# Exported packages carry this generic parser next to the configurator.
try:
    from xcode_project import Project,render,words,version,payload_digest
except ImportError:
    sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'Tools'))
    from xcode_project import Project,render,words,version,payload_digest


def configure(bundle,common=None,target=None,minimum='17.0',dry_run=False, *, plugin, arm64_only=False, cxx17=False):
    bundle=Path(bundle).resolve()
    if bundle.suffix!='.xcodeproj':
        found=list(bundle.glob('*.xcodeproj'))
        if len(found)!=1:raise ValueError('Specify one exported .xcodeproj')
        bundle=found[0]
    root=bundle.parent;path=bundle/'project.pbxproj';text=path.read_text(encoding='utf-8-sig');project=Project(text)
    objects={key:project.plain(key) for key in project.objects}
    apps=[(key,obj) for key,obj in objects.items() if obj.get('isa')=='PBXNativeTarget' and obj.get('productType')=='com.apple.product-type.application' and (not target or obj.get('name')==target)]
    if len(apps)!=1:raise ValueError('Expected one App target; use --target')
    app_id,app=apps[0]
    if not plugin.isidentifier():
        raise ValueError('Invalid plugin identifier')
    exported = root/'Classes/Extensions/CRunFini.mm'
    use_source = plugin == 'Fini' and exported.is_file()
    if use_source and not (root/'OFEFini/Fini/IniStorage.h').is_file():
        raise ValueError('Incomplete exported Fini core')
    # Later configurators must keep the simulator limit of a linked NeoStr.
    arm64_only = arm64_only or any(
        '-lNeoStr_iphonesimulator' in words(objects[key]['buildSettings'].get('OTHER_LDFLAGS[sdk=iphonesimulator*]'))
        for key in objects[app['buildConfigurationList']]['buildConfigurations'])
    for sdk in (() if use_source else ('iphoneos','iphonesimulator')):
        native=root/f'lib{plugin}_{sdk}.a'
        if not native.is_file() or (native.read_bytes()[:8]!=b'!<arch>\n' and native.read_bytes()[:4] not in (b'\xca\xfe\xba\xbe',b'\xbe\xba\xfe\xca',b'\xca\xfe\xba\xbf',b'\xbf\xba\xfe\xca')):raise ValueError('Missing/invalid exported archive: '+str(native))
    destination=root/'Frameworks/OFEEncryption.xcframework';source=Path(common).resolve() if common else destination
    if not (source/'Info.plist').is_file():raise ValueError('Supply the separately built common runtime with --common /path/to/OFEEncryption.xcframework')
    info=plistlib.loads((source/'Info.plist').read_bytes())
    variants = {}
    for entry in info.get('AvailableLibraries', []):
        variant = entry.get('SupportedPlatformVariant', 'device')
        if entry.get('SupportedPlatform') != 'ios' or variant not in ('device', 'simulator'):
            continue

        identifier = entry.get('LibraryIdentifier', '')
        if (not identifier or Path(identifier).name != identifier or identifier in ('.', '..')
                or entry.get('LibraryPath') != 'OFEEncryption.framework'):
            raise ValueError('Invalid OFEEncryption framework slice')

        binary = source / identifier / 'OFEEncryption.framework' / 'OFEEncryption'
        if not binary.is_file() or not binary.stat().st_size:
            raise ValueError('Missing shared framework binary: ' + str(binary))

        variants[variant] = entry.get('SupportedArchitectures', [])

    if 'arm64' not in variants.get('device', []) or 'arm64' not in variants.get('simulator', []):
        raise ValueError('Shared framework requires arm64 device/simulator slices')

    changes={};additions={}
    def current(key):return changes.get(key,objects[key])
    def stable(name):return hashlib.sha256((plugin+' export '+app_id+' '+name).encode()).hexdigest()[:24].upper()
    def add(name,obj):
        key=stable(name)
        if key in objects and objects[key]!=obj:raise ValueError('Project identifier collision: '+key)
        if key not in objects:additions[key]=obj
        return key
    if use_source:
        phases = [key for key in app["buildPhases"] if objects[key].get('isa') == 'PBXSourcesBuildPhase']
        if not phases:
            raise ValueError('App has no Sources build phase')
        found = False
        for phase in phases:
            for key in objects[phase].get('files', []):
                entry = objects[key]
                path_name = objects.get(entry.get('fileRef'), {}).get('path', '')
                if Path(path_name).name == exported.name:
                    found = True
                    settings = dict(entry.get('settings', {}))
                    settings['COMPILER_FLAGS'] = '-std=c++20 -fno-objc-arc -fexceptions -fobjc-exceptions'
                    changes[key] = dict(entry, settings=settings)
        if not found:
            phase = phases[0]
            unit = add('adapter-ref', dict(isa='PBXFileReference', lastKnownFileType='sourcecode.cpp.objcpp',
                       path=exported.relative_to(root).as_posix(), sourceTree='SOURCE_ROOT'))
            build = add('adapter-build', dict(isa='PBXBuildFile', fileRef=unit,
                        settings={'COMPILER_FLAGS':'-std=c++20 -fno-objc-arc -fexceptions -fobjc-exceptions'}))
            changes[phase] = dict(objects[phase], files=[*objects[phase].get('files', []), build])
    refs=[key for key,obj in objects.items() if obj.get('isa')=='PBXFileReference' and obj.get('path')=='Frameworks/OFEEncryption.xcframework']
    ref=refs[0] if refs else add('shared-ref',dict(isa='PBXFileReference',lastKnownFileType='wrapper.xcframework',path='Frameworks/OFEEncryption.xcframework',sourceTree='SOURCE_ROOT'))
    framework_phase=next((phase for phase in app['buildPhases'] if objects[phase]['isa']=='PBXFrameworksBuildPhase'),None)
    if not framework_phase:raise ValueError('App has no Frameworks build phase')
    if not any(objects[file].get('fileRef')==ref for file in objects[framework_phase].get('files',[])):
        build=add('shared-link',dict(isa='PBXBuildFile',fileRef=ref));obj=dict(objects[framework_phase]);obj['files']=[*obj.get('files',[]),build];changes[framework_phase]=obj
    if not any(objects.get(file,{}).get('fileRef')==ref for phase in app['buildPhases'] if objects[phase]['isa']=='PBXCopyFilesBuildPhase' for file in objects[phase].get('files',[])):
        build=add('shared-embed',dict(isa='PBXBuildFile',fileRef=ref,settings={'ATTRIBUTES':['CodeSignOnCopy','RemoveHeadersOnCopy']}))
        phase=add('embed-phase',dict(isa='PBXCopyFilesBuildPhase',buildActionMask='2147483647',dstPath='',dstSubfolderSpec='10',files=[build],name='Embed shared OFEEncryption',runOnlyForDeploymentPostprocessing='0'))
        app=dict(app);app['buildPhases']=[*app['buildPhases'],phase];changes[app_id]=app
    main=objects[project.root.value['rootObject'].value]['mainGroup']
    if not refs:
        obj=dict(current(main));obj['children']=[*obj.get('children',[]),ref];changes[main]=obj
    # Static SDK libraries must use required linkage and explicit build dependencies.
    products={obj.get('productReference'):key for key,obj in objects.items() if obj.get('isa')=='PBXNativeTarget'}
    app=dict(current(app_id));dependencies=list(app.get('dependencies',[]))
    known={objects[dep].get('target') for dep in dependencies}
    for build_id in objects[framework_phase].get('files',[]):
        build = objects[build_id]
        file = objects.get(build.get('fileRef'), {})
        if not file.get('path','').endswith('.a'):continue
        if 'Weak' in build.get('settings',{}).get('ATTRIBUTES',[]):
            replacement=dict(build);settings=dict(build['settings']);settings['ATTRIBUTES']=[value for value in settings['ATTRIBUTES'] if value!='Weak'];replacement['settings']=settings;changes[build_id]=replacement
        dependency=products.get(build['fileRef'])
        if dependency and dependency not in known:
            proxy=add('proxy-'+dependency,dict(isa='PBXContainerItemProxy',containerPortal=project.root.value['rootObject'].value,proxyType='1',remoteGlobalIDString=dependency,remoteInfo=objects[dependency]['name']))
            item=add('dependency-'+dependency,dict(isa='PBXTargetDependency',target=dependency,targetProxy=proxy));dependencies.append(item);known.add(dependency)
    if dependencies!=app.get('dependencies',[]):app['dependencies']=dependencies;changes[app_id]=app
    configs=list(objects[app['buildConfigurationList']]['buildConfigurations'])
    app_configs=set(configs)
    linked={objects[file].get('fileRef') for file in objects[framework_phase].get('files',[])}
    for obj in objects.values():
        if obj.get('isa')=='PBXNativeTarget' and obj.get('productType')=='com.apple.product-type.library.static' and obj.get('productReference') in linked:
            configs.extend(objects[obj['buildConfigurationList']]['buildConfigurations'])
    project_configs=objects[objects[project.root.value['rootObject'].value]['buildConfigurationList']]['buildConfigurations']
    floor=max([minimum]+[objects[key]['buildSettings'].get('IPHONEOS_DEPLOYMENT_TARGET',minimum) for key in set(configs+project_configs)],key=version)
    for key in configs:
        obj=dict(objects[key]);settings=dict(obj['buildSettings'])
        if use_source and key in app_configs:
            paths = words(settings.get('HEADER_SEARCH_PATHS'))
            for folder in ('$(inherited)', '$(SRCROOT)/OFEFini/_DeLib', '$(SRCROOT)/Classes/**'):
                if folder not in paths:
                    paths.append(folder)
            settings['HEADER_SEARCH_PATHS'] = paths
        if key in app_configs:
            for sdk in ('iphoneos', 'iphonesimulator'):
                name = f'OTHER_LDFLAGS[sdk={sdk}*]'
                flags = words(settings.get(name))
                base = words(settings.get('OTHER_LDFLAGS'))
                if base and not any(flags[i:i+len(base)] == base for i in range(len(flags)-len(base)+1)):
                    flags = base + flags

                library = f'-l{plugin}_{sdk}'
                if use_source:
                    flags = [flag for flag in flags if flag != library]
                elif library not in flags:
                    flags.append(library)
                for flag in ('$(inherited)', '-ObjC', '-lc++', '-lz'):
                    if flag not in flags:
                        flags.append(flag)
                settings[name] = flags

            for name, search_path in (
                ('LIBRARY_SEARCH_PATHS', '$(SRCROOT)'),
                ('LD_RUNPATH_SEARCH_PATHS', '@executable_path/Frameworks'),
            ):
                search = words(settings.get(name))
                for item in ('$(inherited)', search_path):
                    if item not in search:
                        search.append(item)
                settings[name] = search

        for name in list(settings):
            if name.split('[',1)[0] in ('ARCHS','VALID_ARCHS','EXCLUDED_ARCHS','ONLY_ACTIVE_ARCH'):del settings[name]
        if cxx17:
            if settings.get('CLANG_CXX_LANGUAGE_STANDARD','') in ('','c++98','gnu++98','c++11','gnu++11','c++14','gnu++14','compiler-default'):
                settings['CLANG_CXX_LANGUAGE_STANDARD'] = 'c++17'
        settings['ARCHS'] = '$(ARCHS_STANDARD)'
        if arm64_only or 'x86_64' not in variants['simulator']:
            settings['ARCHS[sdk=iphonesimulator*]'] = 'arm64'
        settings['ONLY_ACTIVE_ARCH'] = 'NO'
        settings['EXCLUDED_ARCHS'] = ''
        settings['CODE_SIGNING_ALLOWED[sdk=iphonesimulator*]']='NO'
        settings['IPHONEOS_DEPLOYMENT_TARGET']=floor
        obj['buildSettings']=settings
        if obj!=objects[key]:changes[key]=obj
    edits=[]
    for key,obj in changes.items():
        node=project.objects[key];edits.append((node.start,node.end,render(obj,2)))
    if additions:
        at=project.root.value['objects'].end-1
        edits.append((at,at,''.join(key+' = '+render(obj,2)+';\n' for key,obj in additions.items())))
    changed=text
    for start,end,replacement in sorted(edits,reverse=True):changed=changed[:start]+replacement+changed[end:]
    Project(changed)
    updates={path:changed} if changed!=text else {}
    native={key:obj for key,obj in objects.items() if obj.get('isa')=='PBXNativeTarget'}
    for scheme in bundle.glob('xcshareddata/xcschemes/*.xcscheme'):
        old=scheme.read_text();xml=ET.fromstring(old);dirty=False
        for node in xml.iter('BuildableReference'):
            obj=native.get(node.get('BlueprintIdentifier'))
            if not obj:continue
            desired={'ReferencedContainer':'container:'+bundle.name,'BlueprintName':obj['name'],'BuildableName':objects[obj['productReference']]['path']}
            for key,value in desired.items():
                if node.get(key)!=value:node.set(key,value);dirty=True
        if dirty:updates[scheme]=ET.tostring(xml,encoding='unicode')+'\n'
    if dry_run:
        for file,data in updates.items():print(''.join(difflib.unified_diff(file.read_text().splitlines(True),data.splitlines(True),fromfile=str(file),tofile=str(file))))
    else:
        if source!=destination:
            if destination.exists():
                left={p.relative_to(source).as_posix():payload_digest(p) for p in source.rglob('*') if p.is_file()}
                right={p.relative_to(destination).as_posix():payload_digest(p) for p in destination.rglob('*') if p.is_file()}
                if left!=right:
                    changed=sorted(name for name in set(left)|set(right) if left.get(name)!=right.get(name))
                    raise ValueError('Refusing to overwrite a different installed common framework: '+', '.join(changed))
            else:
                destination.parent.mkdir(parents=True,exist_ok=True);shutil.copytree(source,destination)
        for file,data in updates.items():file.write_text(data)
    return len(updates)

def main(plugin, **options):
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('project',type=Path);parser.add_argument('--common',type=Path);parser.add_argument('--target');parser.add_argument('--dry-run',action='store_true');parser.add_argument('--minimum-ios',default='17.0')
    args=parser.parse_args();print('Updated project files:',configure(args.project,args.common,args.target,args.minimum_ios,args.dry_run,plugin=plugin,**options))
