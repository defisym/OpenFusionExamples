#!/usr/bin/env ruby
# Install the runtime class and the built framework into an exported Fusion Xcode project.
require 'fileutils'
require 'pathname'
require 'xcodeproj'

abort 'usage: ruby install.rb Export.xcodeproj OFEVideo.xcframework [application target]' unless (2..3).cover?(ARGV.length)
project_path = File.expand_path(ARGV[0])
framework = File.expand_path(ARGV[1])
abort 'Missing OFEVideo.xcframework' unless File.file?(File.join(framework, 'Info.plist'))
project = Xcodeproj::Project.open(project_path)
apps = project.targets.select { |t| t.product_type == 'com.apple.product-type.application' }
target = ARGV[2] ? apps.find { |t| t.name == ARGV[2] } : (apps.first if apps.length == 1)
abort 'Specify the application target name' unless target
root = File.dirname(project_path)
extensions = File.join(root, 'Classes', 'Extensions')
loader = File.join(extensions, 'CExtLoad.m')
text = File.read(loader)
unless text.include?('#import "CRunFFMpeg.h"')
  abort 'Missing Fusion extension import marker' unless text.sub!(/^([ \t]*\/\/F01[ \t]*\r?)$/, "\\1\n#import \"CRunFFMpeg.h\"")
end
unless text.include?('[[CRunFFMpeg alloc] init]')
  abort 'Missing Fusion extension registration marker' unless text.sub!(/^([ \t]*\/\/F02[ \t]*\r?)$/, "\\1\n    if ([name caseInsensitiveCompare:@\"FFMpeg\"] == NSOrderedSame) object = [[CRunFFMpeg alloc] init];")
end
dest = File.join(root, 'OFEVideo.xcframework')
unless File.expand_path(dest) == framework
  FileUtils.mkdir_p(dest)
  FileUtils.cp_r(File.join(framework, '.'), dest)
end
%w[CRunFFMpeg.h CRunFFMpeg.mm].each { |f| FileUtils.cp(File.join(__dir__, f), File.join(extensions, f)) }
adapter = File.expand_path('../../../iOS/Files/FusionFiles.h', __dir__)
adapter = File.join(__dir__, 'FusionFiles.h') unless File.file?(adapter)
FileUtils.cp(adapter, File.join(extensions, 'FusionFiles.h'))
index = File.expand_path('../../../_DeLib/FileSystem.h', __dir__)
index = File.join(__dir__, 'FileSystem.h') unless File.file?(index)
FileUtils.cp(index, File.join(extensions, 'FileSystem.h'))
def reference(project, root, path)
  project.files.find { |f| f.real_path.expand_path.to_s == path } ||
    project.main_group.new_reference(Pathname.new(path).relative_path_from(Pathname.new(root)).to_s)
end
source = reference(project, root, File.join(extensions, 'CRunFFMpeg.mm'))
reference(project, root, File.join(extensions, 'CRunFFMpeg.h'))
build_file = target.source_build_phase.add_file_reference(source, true)
build_file.settings = (build_file.settings || {}).merge('COMPILER_FLAGS' => '-fno-objc-arc -std=c++17')
binary = reference(project, root, dest)
target.frameworks_build_phase.add_file_reference(binary, true)
embed = target.copy_files_build_phases.find { |phase| phase.dst_subfolder_spec == '10' } || target.new_copy_files_build_phase('Embed Frameworks')
embed.dst_subfolder_spec = '10'
embed.add_file_reference(binary, true).settings = { 'ATTRIBUTES' => %w[CodeSignOnCopy RemoveHeadersOnCopy] }
slices = Xcodeproj::Plist.read_from_path(File.join(framework, 'Info.plist')).fetch('AvailableLibraries')
sim_archs = slices.select { |s| s['SupportedPlatform'] == 'ios' && s['SupportedPlatformVariant'] == 'simulator' }
                  .flat_map { |s| s.fetch('SupportedArchitectures') }.uniq
target.build_configurations.each do |config|
  settings = config.build_settings
  settings['ARCHS[sdk=iphonesimulator*]'] = sim_archs.join(' ') unless sim_archs.empty?
  current = settings['IPHONEOS_DEPLOYMENT_TARGET']
  if !current || current.to_f < 17
    settings['IPHONEOS_DEPLOYMENT_TARGET'] = '17.0'
  end
  paths = Array(settings['LD_RUNPATH_SEARCH_PATHS'] || '$(inherited)')
  paths << '@executable_path/Frameworks' unless paths.join(' ').include?('@executable_path/Frameworks')
  settings['LD_RUNPATH_SEARCH_PATHS'] = paths
end
File.write(loader, text)
project.save
