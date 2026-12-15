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


def publish(source, destination, tools, formats=("pdf", "svg"), scope="all", paper=None,
            staff_size=None, title=None, composer=None):
    if source.stat().st_size > 8 * 1024 * 1024:
        raise ValueError('MusicXML export exceeds 8 MiB')
    xml = source.read_text(encoding='utf-8')
    if re.search(r'<!ENTITY|<!DOCTYPE[^>]*\[', xml, re.I):
        raise ValueError('Unsupported DTD')
    score = ET.fromstring(xml)
    if score.tag != 'score-partwise' or score.find('.//image') is not None:
        raise ValueError('Use uncompressed partwise MusicXML without external images')
    if title:
        work = score.find("work")
        if work is None:
            work = ET.Element("work")
            score.insert(0, work)
        label = work.find("work-title")
        if label is None:
            label = ET.SubElement(work, "work-title")
        label.text = title[:180]
    if composer:
        identification = score.find("identification")
        if identification is None:
            identification = ET.Element("identification")
            part_list = score.find("part-list")
            if part_list is None:
                raise ValueError("Missing part list")
            score.insert(list(score).index(part_list), identification)
        for creator in identification.findall("creator"):
            if creator.get("type") == "composer":
                identification.remove(creator)
        identification.insert(0, ET.Element("creator", {"type": "composer"}))
        identification[0].text = composer[:180]
    parts = score.findall('./part-list/score-part')
    if not 1 <= len(parts) <= 100:
        raise ValueError('Expected 1 to 100 score parts')
    env = dict(os.environ, PATH=str(tools)+os.pathsep+os.environ.get("PATH", ""))
    destination.mkdir(parents=True, exist_ok=False)
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        jobs = list(enumerate([None] + parts))
        if scope == "conductor":
            jobs = jobs[:1]
        if scope == "parts":
            jobs = jobs[1:]
        for j, (i, part) in enumerate(jobs):
            print(f"Studio publishing {j+1} of {len(jobs)}", flush=True)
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
            options = []
            if paper:
                options.append(f'#(set-default-paper-size "{paper}")')
            if staff_size:
                options.append(f'#(set-global-staff-size {staff_size})')
            if options:
                ly = work/'score.ly'
                contents = ly.read_text(encoding="utf-8")
                ly.write_text("\n".join(options) + "\n" + contents, encoding="utf-8")
            for fmt in formats:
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
    p.add_argument('--format', choices=('pdf', 'svg', 'both'), default='both')
    p.add_argument('--scope', choices=('conductor', 'parts', 'all'), default='all')
    p.add_argument('--paper', choices=('a4', 'letter', 'a3'))
    p.add_argument('--staff-size', type=int, choices=range(12, 25), metavar='12–24')
    p.add_argument('--title')
    p.add_argument('--composer')
    args = p.parse_args()
    formats = ('pdf', 'svg') if args.format == 'both' else (args.format,)
    publish(args.musicxml, args.output, args.bin.resolve(), formats,
            args.scope, args.paper, args.staff_size, args.title, args.composer)
