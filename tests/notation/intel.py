"""Run Swift WKWebView probe. Sample new WebKit processes on a dedicated Intel runner."""
import json
import subprocess
from statistics import median
import sys
import time


def snapshot():
    rows=subprocess.check_output(['ps','-axo','pid=,rss=,time=,comm='],text=True)
    for line in rows.splitlines():
        fields=line.strip().split(None,3)
        if len(fields)!=4:
            continue
        pid,rss,elapsed,cmd=fields
        cpu=0.0
        for field in elapsed.split(':'):
            cpu=cpu*60+float(field)
        yield int(pid),int(rss),cpu,cmd

existing={pid for pid,_,_,_ in snapshot()}
start=time.monotonic()
probe=subprocess.Popen(sys.argv[1:],stdout=subprocess.PIPE,text=True)
cpu_by_pid={}
peak=0
samples=[]
while probe.poll() is None:
    rss=0
    for pid,kb,cpu,cmd in snapshot():
        if pid==probe.pid or (pid not in existing and 'com.apple.WebKit.' in cmd):
            rss+=kb
            cpu_by_pid[pid]=cpu
    peak=max(peak,rss)
    samples.append((time.time()*1000,rss,sum(cpu_by_pid.values())))
    time.sleep(.1)
elapsed=time.monotonic()-start
output=probe.communicate()[0]
print(output)
assert probe.returncode==0
data=json.JSONDecoder().raw_decode(output.split('METRICS ')[1])[0]
assert [r['staves'] for r in data]==[10,30,60,100]
for row in data:
    phase = [s for s in samples if row['startEpochMs'] <= s[0] <= row['endEpochMs']]
    idle = [s for s in phase if s[0] >= row['idleEpochMs']]
    assert len(phase) >= 2 and idle, row['staves']
    cpu = phase[-1][2] - phase[0][2]
    phase_elapsed = (phase[-1][0] - phase[0][0])/1000
    print('INTEL_PHASE',json.dumps(dict(staves=row['staves'],peakMiB=round(max(s[1] for s in phase)/1024),
          idleMedianMiB=round(median(s[1] for s in idle)/1024),idleSamples=len(idle),
          cpuSeconds=round(cpu,2),cpuPercent=round(100*cpu/phase_elapsed))))
print('INTEL_TOTAL',json.dumps(dict(processes=len(cpu_by_pid),peakMiB=round(peak/1024),
      cpuSeconds=round(sum(cpu_by_pid.values()),2),wallSeconds=round(elapsed,2),
      cpuPercent=round(sum(cpu_by_pid.values())*100/elapsed))))
