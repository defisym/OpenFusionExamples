import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from configure_export import configure, Project, render


class TestExport(unittest.TestCase):
    def test_framework_and_settings(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for name in ('Classes/Extensions/CRunStringSplitter.mm','Frameworks/OFEEncryption.xcframework/Info.plist',
                         'OFEStringSplitter/_DeLib/Split.cpp'):
                (root/name).parent.mkdir(parents=True,exist_ok=True)
                (root/name).touch()
            project = root/'App.xcodeproj'
            project.mkdir()
            path = project/'project.pbxproj'
            app = dict(isa='PBXNativeTarget',name='Game',buildPhases=['sources','frameworks'],
                       productType='com.apple.product-type.application',buildConfigurationList='config')
            objects = dict(app=app,main=dict(isa='PBXGroup',children=[]),
                           sources=dict(isa='PBXSourcesBuildPhase',files=[]),
                           frameworks=dict(isa='PBXFrameworksBuildPhase',files=[]),
                           root=dict(isa='PBXProject',mainGroup='main',buildConfigurationList='config'),
                           config=dict(isa='XCConfigurationList',buildConfigurations=['debug']),
                           debug=dict(isa='XCBuildConfiguration',name='Debug',
                                      buildSettings=dict(IPHONEOS_DEPLOYMENT_TARGET='18.0',OTHER_LDFLAGS=['-lz'])))
            path.write_text(render(dict(rootObject='root',objects=objects)))
            initial = path.read_bytes()
            self.assertTrue(configure(project,dry_run=True))
            self.assertEqual(path.read_bytes(),initial)
            self.assertTrue(configure(project))
            self.assertFalse(configure(project))
            parsed = Project(path.read_text())
            self.assertEqual(len(parsed.plain('sources')['files']),1)
            self.assertEqual(len(parsed.plain('frameworks')['files']),1)
            self.assertEqual(len(parsed.plain('app')['buildPhases']),3)
            settings = parsed.plain('debug')['buildSettings']
            self.assertEqual(settings['IPHONEOS_DEPLOYMENT_TARGET'],'18.0')
            self.assertIn('-lz',settings['OTHER_LDFLAGS'])
            self.assertIn('-liconv',settings['OTHER_LDFLAGS'])
            self.assertIn('CodeSignOnCopy',path.read_text())

if __name__ == '__main__':
    unittest.main()
