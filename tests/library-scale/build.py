#!/usr/bin/env python3
"""Builds build/library-scale/zuuned-scale: a native build's objects with an
instrumented main.cpp (scale.h). Rebuild that build first. The objects come from
build/, or from the build directory in ZUUNED_SCALE_BUILD: measure an optimized
one (-DCMAKE_BUILD_TYPE=RelWithDebInfo), as releases are."""
from pathlib import Path
import os
import shlex
import subprocess

repo = Path(__file__).resolve().parents[2]
build = Path(os.environ.get('ZUUNED_SCALE_BUILD', repo / 'build')).resolve()
out = repo / 'build' / 'library-scale'
out.mkdir(parents=True, exist_ok=True)
(out / 'scale.h').write_text((repo / 'tests/library-scale/scale.h').read_text())
src = (repo / 'src/main.cpp').read_text()
assert src.count('int main(int argc, char *argv[]) {') == 1, 'main entry point changed; review the probe injection'
assert src.count('    return app.exec();') == 1, 'main exit changed; review the probe injection'
src = src.replace('int main(int argc, char *argv[]) {', '#include "scale.h"\nint main(int argc, char *argv[]) {')
src = src.replace('QSGRendererInterface::OpenGL', 'QSGRendererInterface::Software')
src = src.replace('    return app.exec();', '    scale::start(engine);\n    return app.exec();')
(out / 'main.cpp').write_text(src)
commands = subprocess.check_output(['ninja', '-C', str(build), '-t', 'commands', 'zuuned'], text=True).splitlines()
compile_ = next(shlex.split(c) for c in commands if ' -c ' in c and c.endswith('/src/main.cpp'))
compile_[compile_.index('-o') + 1] = str(out / 'main.o')
compile_[compile_.index('-c') + 1] = str(out / 'main.cpp')
compile_[compile_.index('-MF') + 1] = str(out / 'main.d')
compile_ += ['-I' + str(repo / 'src')] + shlex.split(
    subprocess.check_output(['pkg-config', '--cflags', 'Qt6Test'], text=True))
subprocess.run(compile_, cwd=build, check=True)
link = shlex.split(commands[-1].removeprefix(': && ').removesuffix(' && :'))
link = [str(out / 'main.o') if c == 'CMakeFiles/zuuned.dir/src/main.cpp.o' else c for c in link]
link = [c for c in link if not c.startswith('-Wl,--dependency-file=')]
link[link.index('-o') + 1] = str(out / 'zuuned-scale')
link += ['-lQt6Test']
subprocess.run(link, cwd=build, check=True)
print(out / 'zuuned-scale')
