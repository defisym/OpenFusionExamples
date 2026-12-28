"""Run the probe linked against the packaged arm64 iOS simulator frameworks."""
import json
import os
from pathlib import Path
import subprocess
import sys
from imageio_ffmpeg import get_ffmpeg_exe

work = Path(sys.argv[1]).resolve()
(work/'iphonesimulator-probe').chmod(0o755)
tones = []
for suffix, encoder in [('opus','libopus'),('wv','wavpack')]:
    tone = work/('tone.'+suffix)
    subprocess.run([get_ffmpeg_exe(),'-v','error','-y','-f','lavfi','-i',
                    'sine=frequency=440:duration=3','-c:a',encoder,tone],check=True)
    tones.append(tone)
simctl = ['xcrun','simctl']
devices = json.loads(subprocess.check_output(simctl+['list','devices','available','-j']))['devices']
phone = next(d for runtime in sorted(devices,reverse=True) if '.iOS-' in runtime
             for d in devices[runtime] if d['name'].startswith('iPhone'))
udid = phone['udid']
subprocess.run(simctl+['bootstatus',udid,'-b'],check=True,timeout=300)
try:
    env = dict(os.environ, SIMCTL_CHILD_SDL_AUDIODRIVER='dummy',
               SIMCTL_CHILD_DYLD_FRAMEWORK_PATH=str(work))
    subprocess.run(simctl+['spawn',udid,work/'iphonesimulator-probe',*tones],
                   check=True,env=env,timeout=60)
finally:
    if phone['state']=='Shutdown':
        subprocess.run(simctl+['shutdown',udid],check=True)
