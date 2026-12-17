"""Run full-memory regression images in both Icarus and the C simulator."""
from pathlib import Path
from subprocess import run
from tempfile import TemporaryDirectory
from cc import compile_c, HERE
from opt import DEFAULT_OPT

root = HERE.parent
with TemporaryDirectory() as tmp:
    work = Path(tmp)
    run(['clang','-O2','-Wall','-Werror','emu/main.c','emu/pyro32.c','-o',work/'emu'],
        cwd=root, check=True)
    run(['iverilog','-g2012','-s','tb32','-Ptb32.FULL=1','-o',work/'sim',
         'rtl/alu.sv','rtl/register_file.sv','pyro32/pyro32.sv','pyro32/tb.sv'],
        cwd=root, check=True)
    for level in (0, DEFAULT_OPT):
        for name in ['layout','stdio','decimal','memory']:
            image = compile_c([HERE/'tests'/(name+'.c')], full=True, opt=level)
            image.save(work/'image.hex')
            run([work/'emu','--strict-uninit','--full','--expect','2a','--max-cycles',
                 '5000000','image.hex'], cwd=work, check=True)
            run(['vvp','sim','+expect=2a',f'+words={len(image.words)}',
                 f'+data={(len(image.data)+3)//4}'], cwd=work, check=True)
    from build_engine import build, DOOM
    run(['clang','-O2','-Wall','-Werror','emu/platform_test.c','emu/pyro32.c',
         '-o',work/'bus'], cwd=root, check=True)
    compile_c([HERE/'guest.c', HERE/'tests/guest_probe.c'], [DOOM],
              full=True).save(work/'probe.hex')
    engine = build(work/'engine.hex')
    engine.save(work/'image.hex')
    run(['vvp','sim','+expect=0','+boot',f'+words={len(engine.words)}',
         f'+data={(len(engine.data)+3)//4}'], cwd=work, check=True)
    for name in ['probe','engine']:
        run([work/'bus',name+'.hex',name+'.data.hex',name], cwd=work, check=True)
