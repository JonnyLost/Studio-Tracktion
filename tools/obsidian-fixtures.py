from pathlib import Path
p=Path(__file__).resolve().parents[1]
# Generate portable fixtures from curated JSON and legacy metadata so tests exercise exact factory parameter values.
import json
bank=json.loads((p/'ObsidianFactory.json').read_text()); meta=json.loads((p/'SynthDSP/data/StudioSynthFactory.json').read_text())['parameters']
s='// Generated from ObsidianFactory.json by tools/obsidian-fixtures.py; do not hand edit.\n'
s+='studio::obsidian::Definition fixture(int preset) {\nusing namespace studio::obsidian;\nDefinition d;\n'
for index,root in enumerate(bank[:2]): # Legacy golden fixtures; Z2 tests construct explicit evolution settings.
 s+=f'if(preset=={index}) {{\n'
 for node in root['preset']['patch']['nodes']:
  s+='{ Node n;'+f'n.id={node["id"]}; n.kind=Kind::{node["type"]}; n.inputs={{'+','.join(map(str,node['inputs']))+'};'+f'n.gain={node["gain"]}f; n.pan={float(node["pan"])}f; n.cutoff={float(node["cutoff"])}f;\n'
  s+=f'n.motionGain={float(node.get("motionGain",0))}f;n.motionOctaves={float(node.get("motionOctaves",0))}f;\n'
  if node['type']=='source':
   raw=node['source'];layer=raw['layers'][0];family=layer['engine']; values={str(x['id']):x['initial'] for x in meta[family]};values.update(layer[family+'Patch']['values'])
   s+=f'n.source.count=1; n.source.gain={raw["output"]}f; auto& l=n.source.layers[0];l.family=studio::synth::Family::{family};l.voices=4;l.gain=1;\n'
   for k,v in values.items():s+=f'l.values[{k}]={float(v)}f;'
   for route in raw.get('modulation',{}).get('routes',[]):
    if route.get('enabled'):
     family=layer['engine'];param=int(route['destination'][family]['_0']);m=meta[family][param]
     s+=f'n.source.routes[n.source.routeCount++]={{studio::synth::Source::macro,{{0,{param},{float(m["minimum"])}f,{float(m["maximum"])}f,{str(m["logarithmic"]).lower()}}},{float(route["depth"])}f}};'
  s+='d.nodes.push_back(std::move(n));}\n' 
 s+='}\n'
s+='return d;}\n';s=s.replace('=1f','=1.0f')
(p/'tests/ObsidianFixtures.h').write_text(s)
