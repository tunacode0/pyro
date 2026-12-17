"""Run the SDK's AUD1 example with a runner built from the audio branch."""
import argparse
from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from pyro import build, DEFAULT_OPT

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('runner', type=Path)
args = parser.parse_args()

with TemporaryDirectory() as tmp:
    work = Path(tmp)
    for opt in (0, DEFAULT_OPT):
        image = build(HERE.parent/'examples/audio', opt, work/'audio.hex')[0]
        output = work/f'O{opt}.wav'
        subprocess.run([args.runner.resolve(), '--strict-uninit', '--frame-ms','100',
                        '--audio-wav',output,image], check=True, timeout=30)
        # AUD1 currently writes a fixed 44-byte header. Validate the
        # sample payload separately from the host's WAV format tag.
        data = output.read_bytes()
        assert data[:4] == b'RIFF' and data[8:16] == b'WAVEfmt '
        assert struct.unpack_from('<HI',data,22) == (2,8000)
        assert data[36:40] == b'data' and struct.unpack_from('<I',data,40)[0] == 64*4
        samples = list(struct.iter_unpack('<hh',data[44:]))
        assert samples == [(4000,-4000) if i%16<8 else (-4000,4000) for i in range(64)]
        print(f'AUD1 O{opt}: exact 64 stereo frames at 8 kHz')
