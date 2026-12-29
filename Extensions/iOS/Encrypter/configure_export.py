"""Link the exported adapter and embed the shared framework once in the selected app."""
import argparse
import hashlib
import json
from pathlib import Path
from xcode_project import Project, payload_digest, render, version, words


def configure(bundle, target=None, dry_run=False):
    bundle = Path(bundle).resolve()
    if bundle.suffix != '.xcodeproj':
        projects = list(bundle.glob('*.xcodeproj'))
        if len(projects) != 1:
            raise ValueError('Specify one exported .xcodeproj')
        bundle = projects[0]
    root = bundle.parent
    source = 'Classes/Extensions/CRunEncrypter.mm'
    framework = 'Frameworks/OFEEncryption.xcframework'
    expected = json.loads((root/'OFEEncrypter/framework.json').read_bytes())
    if not (root/source).is_file() or not expected:
        raise ValueError('Incomplete Encrypter export')
    for name, digest in expected.items():
        if payload_digest(root/framework/name) != digest:
            raise ValueError('Conflicting shared framework: ' + name)

    path = bundle/'project.pbxproj'
    text = path.read_text(encoding='utf-8-sig')
    project = Project(text)
    objects = {key: project.plain(key) for key in project.objects}
    apps = [key for key, obj in objects.items() if obj['isa'] == 'PBXNativeTarget'
            and obj.get('productType') == 'com.apple.product-type.application'
            and (not target or obj['name'] == target)]
    if len(apps) != 1:
        raise ValueError('Use --target to select one application')
    app_id = apps[0]
    app = objects[app_id]
    project_settings = objects[project.root.value['rootObject'].value]
    group = objects[project_settings['mainGroup']]

    def add(label, **fields):
        key = hashlib.sha256(('Encrypter '+app_id+' '+label).encode()).hexdigest()[:24].upper()
        if key in objects:
            raise ValueError('Project identifier collision: ' + key)
        objects[key] = fields
        return key

    def phase(kind):
        return next(objects[k] for k in app['buildPhases'] if objects[k]['isa'] == kind)

    def reference(name, kind):
        matches = [k for k, obj in objects.items() if obj['isa'] == 'PBXFileReference'
                   and obj.get('path') == name]
        if len(matches) > 1:
            raise ValueError('Ambiguous reference: ' + name)
        if matches:
            return matches[0]
        ref = add(name, isa='PBXFileReference', path=name, sourceTree='SOURCE_ROOT',
                  lastKnownFileType=kind)
        group['children'].append(ref)
        return ref

    # Fusion can compile extensions in a linked static Runtime target.
    targets = [app]
    links = phase('PBXFrameworksBuildPhase')['files']
    products = {objects[k].get('fileRef') for k in links}
    targets.extend(obj for obj in objects.values() if obj['isa'] == 'PBXNativeTarget'
                   and obj.get('productType') == 'com.apple.product-type.library.static'
                   and obj.get('productReference') in products)
    units = []
    for owner in targets:
        for key in owner['buildPhases']:
            if objects[key]['isa'] == 'PBXSourcesBuildPhase':
                for file in objects[key]['files']:
                    ref = objects.get(objects[file].get('fileRef'), {})
                    if Path(ref.get('path', '')).name == Path(source).name:
                        units.append(objects[file])
    if not units:
        ref = reference(source, 'sourcecode.cpp.objcpp')
        key = add('adapter', isa='PBXBuildFile', fileRef=ref)
        phase('PBXSourcesBuildPhase')['files'].append(key)
        units.append(objects[key])
    if len(units) != 1:
        raise ValueError('Duplicate Encrypter source')
    settings = units[0].setdefault('settings', {})
    flags = settings.get('COMPILER_FLAGS', '')
    for flag in ('-std=c++17', '-fno-objc-arc', '-fobjc-exceptions'):
        if flag not in words(flags):
            flags = (flags + ' ' + flag).strip()
    settings['COMPILER_FLAGS'] = flags

    ref = reference(framework, 'wrapper.xcframework')
    count = sum(objects[k].get('fileRef') == ref for k in links)
    if count > 1:
        raise ValueError('Duplicate shared framework linkage')
    if not count:
        links.append(add('link', isa='PBXBuildFile', fileRef=ref))
    copies = [objects[k] for phase_id in app['buildPhases'] for block in [objects[phase_id]]
              if block['isa'] == 'PBXCopyFilesBuildPhase' and block.get('dstSubfolderSpec') == '10'
              for k in block['files'] if objects[k].get('fileRef') == ref]
    if len(copies) > 1:
        raise ValueError('Duplicate shared framework embedding')
    if not copies:
        key = add('copy', isa='PBXBuildFile', fileRef=ref)
        copies.append(objects[key])
        app['buildPhases'].append(add('embed', isa='PBXCopyFilesBuildPhase',
            buildActionMask='2147483647', dstPath='', dstSubfolderSpec='10', files=[key],
            name='Embed shared OFEEncryption', runOnlyForDeploymentPostprocessing='0'))
    attributes = copies[0].setdefault('settings', {}).setdefault('ATTRIBUTES', [])
    for attr in ('CodeSignOnCopy', 'RemoveHeadersOnCopy'):
        if attr not in attributes:
            attributes.append(attr)

    def configs(owner):
        return [objects[k] for k in objects[owner['buildConfigurationList']]['buildConfigurations']]

    deployment = 'IPHONEOS_DEPLOYMENT_TARGET'
    inherited = {c['name']: c['buildSettings'].get(deployment, '0') for c in configs(project_settings)}
    for owner in targets:
        for config in configs(owner):
            settings = config['buildSettings']
            current = settings.get(deployment, inherited.get(config['name'], '0'))
            if current == '$(inherited)':
                current = inherited.get(config['name'], '0')
            if version(current) < version('17.0'):
                settings[deployment] = '17.0'
            for name, value in [('HEADER_SEARCH_PATHS', '$(SRCROOT)/Classes/**'),
                                ('LD_RUNPATH_SEARCH_PATHS', '@executable_path/Frameworks'),
                                ('OTHER_LDFLAGS', '-ObjC')]:
                if owner is not app and name != 'HEADER_SEARCH_PATHS':
                    continue
                values = words(settings.get(name))
                for item in ('$(inherited)', value):
                    if item not in values:
                        values.append(item)
                settings[name] = values

    edits = [(node.start, node.end, render(objects[key], 2))
             for key, node in project.objects.items() if objects[key] != project.plain(key)]
    at = project.root.value['objects'].end - 1
    additions = ''.join(key + ' = ' + render(obj, 2) + ';\n'
                        for key, obj in objects.items() if key not in project.objects)
    changed = text[:at] + additions + text[at:]
    for start, end, data in sorted(edits, reverse=True):
        changed = changed[:start] + data + changed[end:]
    Project(changed)
    if changed != text and not dry_run:
        path.write_text(changed, encoding='utf-8')
    return changed != text


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('project', type=Path)
    parser.add_argument('--target')
    parser.add_argument('--dry-run', action='store_true')
    args = parser.parse_args()
    print('Project changes:', configure(args.project, args.target, args.dry_run))
