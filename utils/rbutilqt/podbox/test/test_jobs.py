"""Runs the PodBox Installer's library jobs on a made-up player.

usage: test_jobs.py <PodBoxInstaller executable>

Makes a player in a temporary folder -- .rockbox with the library layout
this tree writes, a Target naming a 4G, and a few generated WAV tracks --
runs --update-library on it, and checks the files each job writes. It is the
workflow's proof, on each system, that the jobs are linked in and that
soundscan loads the codecs beside the executable.
"""
import math
import os
import re
import struct
import subprocess
import sys
import tempfile
import wave

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..', '..', '..'))


def library_format():
    text = open(os.path.join(ROOT, 'apps-ipod', 'system', 'library_files.h'),
                encoding='utf-8').read()
    return int(re.search(r'#define LIBRARY_FORMAT (\d+)', text).group(1))


def tone(path, freq, seconds=40, rate=44100):
    with wave.open(path, 'wb') as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(rate)
        frames = bytearray()
        for i in range(rate * seconds):
            # A beat every half second, so the tempo finder has something
            amp = 12000 if (i % (rate // 2)) < rate // 20 else 3000
            v = int(amp * math.sin(2 * math.pi * freq * i / rate))
            frames += struct.pack('<hh', v, v)
        w.writeframes(bytes(frames))


def main():
    exe = os.path.abspath(sys.argv[1])
    with tempfile.TemporaryDirectory() as player:
        lib = os.path.join(player, '.rockbox', 'library')
        os.makedirs(os.path.join(lib, 'cache'))
        with open(os.path.join(lib, 'format.dat'), 'wb') as f:
            f.write(struct.pack('<IHHI3iI', 0x544f594c, library_format(),
                                0, 0, 0, 0, 0, 0))
        with open(os.path.join(player, '.rockbox', 'rockbox-info.txt'), 'w') as f:
            f.write('Target: ipod4g\nVersion: test\n')
        album = os.path.join(player, 'Music', 'Test Artist', 'Test Album')
        os.makedirs(album)
        for n, freq in enumerate((220, 330, 440), 1):
            tone(os.path.join(album, '%02d Track.wav' % n), freq)

        run = subprocess.run([exe, '--update-library', player],
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                             text=True, errors='replace')
        print(run.stdout)
        failures = []
        if run.returncode != 0:
            failures.append('--update-library exited %d' % run.returncode)
        for want in ('database/database_idx.tcd', 'sound.dat'):
            if not os.path.isfile(os.path.join(lib, want)):
                failures.append('no .rockbox/library/' + want)
        if 'unreadable' in run.stdout and ' 0 unreadable' not in run.stdout:
            failures.append('soundscan could not read the tracks: codecs?')
        if failures:
            print('FAILED: ' + '; '.join(failures))
            return 1
        print('The library jobs ran and wrote their files.')
        return 0


if __name__ == '__main__':
    sys.exit(main())
