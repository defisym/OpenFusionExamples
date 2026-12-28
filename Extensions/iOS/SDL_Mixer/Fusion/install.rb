#!/usr/bin/env ruby
# Run from an exported project with the xcodeproj gem installed.
require 'xcodeproj'
require 'pathname'
abort 'Usage: ruby install.rb Export.xcodeproj [app target]' unless (1..2).cover?(ARGV.length)
root = File.dirname(File.expand_path(ARGV.first))
project = Xcodeproj::Project.open(ARGV.first)
apps = project.targets.select { |t| t.product_type == 'com.apple.product-type.application' }
app = ARGV[1] ? apps.find { |t| t.name == ARGV[1] } : (apps.first if apps.length == 1)
abort 'Specify the application target' unless app
embed = app.copy_files_build_phases.find { |p| p.dst_subfolder_spec == '10' } || app.new_copy_files_build_phase('Embed Frameworks')
embed.dst_subfolder_spec = '10'
%w[OFEMixer OFEEncryption].each do |name|
  path = "Frameworks/#{name}.xcframework"
  abort "Missing #{path}" unless File.file?(File.join(root, path, 'Info.plist'))
  ref = project.files.find { |f| f.real_path.expand_path.to_s == File.join(root, path) } || project.main_group.new_reference(path)
  app.frameworks_build_phase.add_file_reference(ref, true)
  embed.add_file_reference(ref, true).settings = { 'ATTRIBUTES' => %w[CodeSignOnCopy RemoveHeadersOnCopy] }
end
# FusionFiles uses std::filesystem. Scope the compiler flags to this adapter.
app.source_build_phase.files.each do |file|
  next unless File.basename(file.file_ref&.path.to_s) == 'CRunSDL_Mixer.mm'
  file.settings ||= {}
  flags = file.settings.fetch('COMPILER_FLAGS', '').to_s
  flags = flags.gsub(/(?:^|\s)-std=(?:gnu|c)\+\+(?:98|03|11|14)\b/, '')
  flags += ' -std=c++17' unless flags.include?('-std=')
  flags += ' -fno-objc-arc' unless flags.include?('-fno-objc-arc')
  file.settings['COMPILER_FLAGS'] = flags.strip
end
app.build_configurations.each do |config|
  s = config.build_settings
  s['ARCHS[sdk=iphonesimulator*]'] = 'arm64'
  s['IPHONEOS_DEPLOYMENT_TARGET'] = '17.0' if s['IPHONEOS_DEPLOYMENT_TARGET'].to_f < 17
  paths = Array(s['LD_RUNPATH_SEARCH_PATHS'] || '$(inherited)')
  paths << '@executable_path/Frameworks' unless paths.join(' ').include?('@executable_path/Frameworks')
  s['LD_RUNPATH_SEARCH_PATHS'] = paths
end
project.save
