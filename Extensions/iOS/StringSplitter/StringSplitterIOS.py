"""Export original C++ sources for compilation with Fusion's application SDK."""
from pathlib import Path
import plistlib
import sys

IOS = Path(__file__).resolve().parent.parent
EXT = IOS.parent
sys.path.insert(0,str(IOS/'Tools'))
import make_ext

DELIB = ('FileSystem.h GeneralDefinition.h GeneralMacros.h PathUtilities.h MemoryConstants.h HashUtilities.h '
         'StringTraits.h StringConversion.h UnicodeConversion.h StringUtilities.h StringSplit.h '
         'ArithmeticTraits.h ArithmeticUtilities.h ContainerUtilities.h Split.h Split.cpp Encryption/CAPI.h').split()


def payload(common):
    framework = common/'OFEEncryption.xcframework'
    libraries = plistlib.loads((framework/'Info.plist').read_bytes())['AvailableLibraries']
    variants = {}
    for entry in libraries:
        variant = entry.get('SupportedPlatformVariant','device')
        identifier = entry['LibraryIdentifier']
        if (entry['SupportedPlatform'] != 'ios' or variant in variants or
                not identifier or Path(identifier).name != identifier or identifier in ('.','..') or
                entry['LibraryPath'] != 'OFEEncryption.framework'):
            raise ValueError('Invalid OFEEncryption slice')
        variants[variant] = sorted(entry['SupportedArchitectures'])
        folder = framework/identifier/entry['LibraryPath']
        for name in ('OFEEncryption','Info.plist','Headers/CAPI.h','Modules/module.modulemap'):
            if not (folder/name).stat().st_size:
                raise ValueError('Empty shared runtime file '+name)
        if (folder/'Headers/CAPI.h').read_bytes().replace(b'\r\n',b'\n') != (EXT/'_DeLib/Encryption/CAPI.h').read_bytes().replace(b'\r\n',b'\n'):
            raise ValueError('Stale Encryption ABI')
    if variants != {'device':['arm64'], 'simulator':['arm64','x86_64']}:
        raise ValueError('Incomplete Apple slices')
    files = {
        'Classes/Extensions/CRunStringSplitter.h': (IOS/'StringSplitter/Runtime/CRunStringSplitter.h').read_bytes(),
        'Classes/Extensions/CRunStringSplitter.m': b'#import "CRunStringSplitter.h"\n',
        'Classes/Extensions/CRunStringSplitter.mm': b'''#define SPLIT_NO_FILE
#ifndef DELIB_ACP_ENCODING
#define DELIB_ACP_ENCODING "GBK"
#endif
#include "../../OFEStringSplitter/_DeLib/Split.cpp"
#include "../../OFEStringSplitter/iOS/StringSplitter/Runtime/CRunStringSplitter.mm"
''',
        'xcode_project.py': (IOS/'Tools/xcode_project.py').read_bytes(),
        'configure_stringsplitter_export.py': (IOS/'StringSplitter/configure_export.py').read_bytes(),
        'Frameworks/Licenses/OpenSSL-LICENSE.txt': (common/'OpenSSL-LICENSE.txt').read_bytes()
    }
    sources = ['_DeLib/'+name for name in DELIB] + [
        'StringSplitter/Definition.h','StringSplitter/Events.h','_3rdLib/RegexHelper.h',
        'iOS/Files/FusionFiles.h','iOS/Helpers/StringListRef.h','iOS/StringSplitter/Runtime/CRunStringSplitter.mm']
    sources += [p.relative_to(EXT).as_posix() for p in (EXT/'_3rdLib/Boost').rglob('*')
                if p.is_file() and (p.suffix in ('.hpp','.h','.ipp') or p.name=='LICENSE_1_0.txt')]
    for name in sources:
        files['OFEStringSplitter/'+name] = (EXT/name).read_bytes()
    for file in framework.rglob('*'):
        if file.is_file():
            files['Frameworks/'+file.relative_to(common).as_posix()] = file.read_bytes()
    return files


def package(common, output):
    files = payload(common)
    output.parent.mkdir(parents=True, exist_ok=True)
    make_ext.write_extension('StringSplitter',files,output)
    files['project.txt'] = make_ext.project_metadata('StringSplitter',files)
    return files
