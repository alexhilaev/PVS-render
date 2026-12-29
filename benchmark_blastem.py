#!/usr/bin/env python3
"""Read-only BlastEm debugger benchmark; no ROM instrumentation.
Run with python3 -I benchmark_blastem.py --help. Cycles are emulator master
clocks, not host time. Debugger pauses are excluded. NTSC Genesis only.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import pty
import re
import select
import subprocess
import time

ROOT = Path(__file__).resolve().parent

class Debugger:
    def __init__(self, emulator, rom):
        self.master, slave = pty.openpty()
        self.proc = subprocess.Popen([str(emulator), '-r', 'U', '-d', str(rom)],
                                     stdin=slave, stdout=slave, stderr=slave,
                                     cwd=ROOT)
        os.close(slave)
        self.transcript = ''
        self.prompt()

    def prompt(self, timeout=20):
        data = b''
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            if select.select([self.master], [], [], .1)[0]:
                data += os.read(self.master, 65536)
                if data.rstrip().endswith(b'>'):
                    text = data.decode(errors='replace')
                    self.transcript += text
                    return text
            if self.proc.poll() is not None:
                raise RuntimeError('Emulator exited')
        raise TimeoutError(data.decode(errors='replace'))

    def command(self, cmd):
        os.write(self.master, (cmd + '\n').encode())
        return self.prompt()

    def value(self, expression):
        text = self.command('p ' + expression)
        return int(re.search(re.escape(expression) + r': (-?\d+)', text)[1])

    def stamp(self):
        return self.value('frame'), self.value('cycles')

    def breakpoint(self, address):
        text = self.command(f'b {address:x}')
        return int(re.search(r'Breakpoint (\d+) set', text)[1])

    def close(self):
        self.proc.kill()
        self.proc.wait(timeout=3)
        os.close(self.master)


def symbols(elf):
    result = {}
    for line in subprocess.check_output(['m68k-linux-gnu-nm', '-n', str(elf)], text=True).splitlines():
        parts = line.split()
        if len(parts) == 3:
            result[parts[2]] = int(parts[0], 16)
    return result


def capture_running(emulator, rom, output):
    # Debugger stops can leave the SDL/OpenGL window black; use a separate,
    # normally running process for visual evidence, never a paused window.
    with output.with_suffix('.emulator.log').open('w') as log:
        proc = subprocess.Popen([str(emulator), '-r', 'U', str(rom)], cwd=ROOT,
                                stdin=subprocess.DEVNULL, stdout=log, stderr=log)
        try:
            time.sleep(5)
            windows = subprocess.check_output(['xdotool', 'search', '--all', '--onlyvisible',
                                               '--pid', str(proc.pid), '--name', 'BlastEm'], text=True).split()
            if not windows:
                raise RuntimeError('No visible emulator window')
            subprocess.run(['import', '-window', windows[0], str(output)], check=True)
        finally:
            proc.kill()
            proc.wait(timeout=3)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--emulator', type=Path, default=ROOT.parent/'blastem/blastem')
    parser.add_argument('--rom', type=Path, default=ROOT/'pvs.md')
    parser.add_argument('--elf', type=Path, default=ROOT/'pvs.elf')
    parser.add_argument('--function', default='render', help='ELF symbol to bracket')
    parser.add_argument('--samples', type=int, default=12)
    parser.add_argument('--max-render-frames', type=int, default=8,
                        help='Safety limit for one render; raise for intrusive profiling')
    parser.add_argument('--screenshot', type=Path)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    syms = symbols(args.elf)
    debug = Debugger(args.emulator, args.rom)
    result = {'function': args.function, 'build_config': (ROOT/'.build-config').read_text().strip(),
              'rom_sha256': hashlib.sha256(args.rom.read_bytes()).hexdigest(),
              'elf_sha256': hashlib.sha256(args.elf.read_bytes()).hexdigest(), 'samples': []}
    result['max_render_frames'] = args.max_render_frames
    result['stage_counter_unit'] = ('scanlines_ntsc_or_pal_frame_scaled'
                                    if '-DPROFILE_STAGES=3' in result['build_config']
                                    else 'vblanks')
    try:
        debug.breakpoint(syms[args.function])
        debug.command('c')
        ret = debug.value('(a7).l')
        debug.breakpoint(ret)
        start = debug.stamp()
        completed = 0
        while completed < args.samples + 2:
            text = debug.command('c')
            stops = re.findall(r'^([0-9A-Fa-f]+): ', text, re.MULTILINE)
            if not stops:
                raise RuntimeError('Unidentified stop: ' + text)
            pc = int(stops[-1], 16)
            if pc == syms[args.function]:
                # Old BlastEm sometimes misses the return hook and reports an
                # unnumbered entry stop. Restart the interval, never combine
                # two renders or include upload/wait in render measurements.
                start = debug.stamp()
                continue
            if pc != ret:
                raise RuntimeError('Unexpected PC: ' + text)
            end = debug.stamp()
            frame_ticks = debug.value(f'${syms["frame_ticks"]:x}.l')
            clocks = (end[1]-start[1]) & 0xffffffff
            if clocks > args.max_render_frames*896040:
                raise RuntimeError('Render interval exceeds configured safety limit')
            row = {'start': start, 'end': end, 'render_master_clocks': clocks,
                   'previous_frame_vblanks': frame_ticks}
            for name in ('raster_ticks', 'geometry_ticks', 'traversal_ticks',
                         'surface_ticks', 'flat_ticks', 'wall_ticks',
                         'transform_ticks', 'clipping_ticks', 'projection_ticks', 'column_ticks',
                         'stair_block_calls',
                         'stair_block_columns', 'stair_block_surfaces'):
                if name in syms:
                    row[name] = debug.value(f'${syms[name]:x}.l')
            if completed >= 2:
                result['samples'].append(row)
            completed += 1
        args.output.write_text(json.dumps(result, indent=2)+'\n')
        print(json.dumps(result, indent=2), flush=True)
    finally:
        args.output.with_suffix('.debugger.log').write_text(debug.transcript)
        debug.close()
    if args.screenshot:
        capture_running(args.emulator, args.rom, args.screenshot)

if __name__ == '__main__':
    main()
