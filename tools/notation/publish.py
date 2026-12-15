#!/usr/bin/env python3
"""On-demand publisher for *trusted* local score exports. No server or playback."""
import argparse
import copy
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import xml.etree.ElementTree as ET


def publish(source, destination, tools):
    if source.stat().st_size > 8 * 1024 * 1024:
        raise ValueError('MusicXML export exceeds 8 MiB')
    xml = source.read_text(encoding='utf-8')
    if re.search(r'<!ENTITY|<!DOCTYPE[^>]*\[', xml, re.I):
        raise ValueError('Unsupported DTD')
    score = ET.fromstring(xml)
    if score.tag != 'score-partwise' or score.find('.//image') is not None:
        raise ValueError('Use uncompressed partwise MusicXML without external images')
    parts = score.findall('./part-list/score-part')
    if not 1 <= len(parts) <= 100:
        raise ValueError('Expected 1 to 100 score parts')
    env = dict(os.environ, PATH=str(tools)+os.pathsep+os.environ.get("PATH", ""))
    destination.mkdir(parents=True, exist_ok=False)
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        for i, part in enumerate([None] + parts):
            doc = copy.deepcopy(score)
            name = 'Conductor'
            if part is not None:
                pid = part.attrib['id']
                label = part.findtext('part-name') or 'Part'
                name = f'{i:02d}-' + re.sub('[^a-zA-Z0-9_-]', '-', label)[:48]
                listing = doc.find('part-list')
                for item in list(listing):
                    if item.tag != 'score-part' or item.get('id') != pid:
                        listing.remove(item)
                for item in doc.findall('part'):
                    if item.get('id') != pid:
                        doc.remove(item)
                if len(doc.findall('part')) != 1:
                    raise ValueError('Missing or duplicate part ID')
                title = doc.find('work/work-title')
                if title is not None:
                    title.text = (title.text or 'Score') + ' — ' + label
            ET.ElementTree(doc).write(work/'score.xml', encoding='utf-8', xml_declaration=True)
            subprocess.run([tools/'musicxml2ly', '--npl', '-o', 'score.ly', 'score.xml'],
                           cwd=work, env=env, check=True, timeout=90)
            for fmt in ('pdf','svg'):
                subprocess.run([tools/'lilypond', '--'+fmt, '-o', name, 'score.ly'],
                               cwd=work, env=env, check=True, timeout=180)
                outputs = list(work.glob(name+'*.'+fmt))
                if not outputs:
                    raise RuntimeError('No '+fmt+' output for '+name)
                for file in outputs:
                    shutil.copyfile(file, destination/file.name)


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('musicxml', type=Path)
    p.add_argument('output', type=Path, help='New output directory')
    p.add_argument('--bin', type=Path, required=True, help='Local LilyPond bin directory')
    args = p.parse_args()
    publish(args.musicxml, args.output, args.bin.resolve())
