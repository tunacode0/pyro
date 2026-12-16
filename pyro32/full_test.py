"""Run full-memory regression images in both Icarus and the C simulator."""
from pathlib import Path
from subprocess import run
from tempfile import TemporaryDirectory
from cc import compile_c, HERE

root = HERE.parent
with TemporaryDirectory() as tmp:
    work = Path(tmp)
    run(['clang','-O2','-Wall','-Werror','emu/main.c','emu/pyro32.c','-o',work/'emu'],
        cwd=root, check=True)
    run(['iverilog','-g2012','-s','tb32','-Ptb32.FULL=1','-o',work/'sim',
         'rtl/alu.sv','rtl/register_file.sv','pyro32/pyro32.sv','pyro32/tb.sv'],
        cwd=root, check=True)
    for name in ['layout','stdio','decimal']:
        image = compile_c([HERE/'tests'/(name+'.c')], full=True)
        image.save(work/'image.hex')
        run([work/'emu','--strict-uninit','--full','--expect','2a','--max-cycles',
             '1000000','image.hex'], cwd=work, check=True)
        run(['vvp','sim','+expect=2a',f'+words={len(image.words)}',
             f'+data={(len(image.data)+3)//4}'], cwd=work, check=True)
