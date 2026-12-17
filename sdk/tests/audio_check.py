"""Run the SDK's AUD1 example with a runner built from the audio branch."""
import argparse
from pathlib import Path
import struct
import subprocess
import sys
import wave
from tempfile import TemporaryDirectory

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from pyro import build, DEFAULT_OPT, find_runner

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('runner', type=Path, nargs='?')
args = parser.parse_args()

with TemporaryDirectory() as tmp:
    work = Path(tmp)
    for opt in (0, DEFAULT_OPT):
        image = build(HERE.parent/'examples/audio', opt, work/'audio.hex')[0]
        output = work/f'O{opt}.wav'
        subprocess.run([args.runner.resolve() if args.runner else find_runner(), '--strict-uninit', '--frame-ms','100',
                        '--audio-wav',output,image], check=True, timeout=30)
        with wave.open(str(output), 'rb') as wav:
            assert (wav.getnchannels(), wav.getsampwidth(), wav.getframerate(),
                    wav.getnframes()) == (2, 2, 8000, 64)
            samples = list(struct.iter_unpack('<hh', wav.readframes(64)))
        assert samples == [(4000,-4000) if i%16<8 else (-4000,4000) for i in range(64)]
        print(f'AUD1 O{opt}: exact 64 stereo frames at 8 kHz')
