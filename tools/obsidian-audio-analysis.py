"""Analyze the actual exported Motion comparisons; objective measurements, not listening approval."""
import sys,wave,csv
from pathlib import Path
import numpy as np
folder=Path(sys.argv[1])
rows=[]
for f in sorted(folder.glob('*.wav')):
 with wave.open(str(f),'rb') as w:
  rate=w.getframerate();x=np.frombuffer(w.readframes(w.getnframes()),'<i2').astype(float).reshape(-1,2)/32768
 mono=x.mean(axis=1);centroids=[];high=[];rms=[]
 for i in range(4*rate,len(mono)-4096,2048):
  y=mono[i:i+4096];s=np.abs(np.fft.rfft(y*np.hanning(4096)))**2;hz=np.fft.rfftfreq(4096,1/rate)
  centroids.append(float((s*hz).sum()/max(s.sum(),1e-30)));high.append(float(s[hz>1500].sum()/max(s.sum(),1e-30)));rms.append(float(np.sqrt((y*y).mean())))
 rows.append(dict(file=f.name,peak=float(np.abs(x).max()),rms=float(np.sqrt((x[4*rate:]**2).mean())),centroid_hz=float(np.mean(centroids)),centroid_std_hz=float(np.std(centroids)),energy_above_1500_fraction=float(np.mean(high)),window_rms_std=float(np.std(rms))))
with (folder/'spectral-analysis.csv').open('w') as out:
 writer=csv.DictWriter(out,fieldnames=rows[0].keys());writer.writeheader();writer.writerows(rows)
for r in rows:print(r)
