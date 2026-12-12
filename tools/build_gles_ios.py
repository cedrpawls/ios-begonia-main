#!/usr/bin/env python3
"""Build the pinned Panfrost GLES compositor library separately; never install."""
from pathlib import Path
import argparse,os,shutil,subprocess,sys
root=Path(__file__).resolve().parents[1];p=argparse.ArgumentParser(description=__doc__);p.add_argument('--sdk',type=Path,required=True);p.add_argument('--frontend',action='store_true');a=p.parse_args()
subprocess.run([sys.executable,str(root/'tools/prepare_gles_userland.py')],check=True)
mesa=root/'upstream/mesa-gles-25/mesa-25.0.7';out=root/'out/gles-ios-build';viva=root/'upstream/viva-gpu'
repo=root/'upstream/hakios-xnu-kernel';hostbin=repo/'xnu-deps/host/bin'
config=root/'out/gles-ios-arm64.ini';sdk=str(a.sdk.resolve())
is_darwin=(sys.platform=='darwin')
if is_darwin:
    cc_bin=['xcrun','clang'];cxx_bin=['xcrun','clang++'];ar_bin=['xcrun','ar'];strip_bin=['xcrun','strip']
    flags=['-target','arm64-apple-ios16.5','-isysroot',sdk,'-I'+str(root/'userland/vulkan/compat')]
    meson_bin=str(viva/'.venv/bin/meson');ninja_bin=str(viva/'.venv/bin/ninja')
    env=dict(os.environ,PATH=':'.join(map(str,[viva/'.venv/bin',viva/'mesa/build-macos/src/compiler/clc',viva/'mesa/build-macos/src/compiler/spirv',viva/'mesa/build-macos/src/panfrost/clc']))+':'+os.environ['PATH'])
else:
    cc_bin=[str(hostbin/'xnu-clang')];cxx_bin=[str(hostbin/'xnu-clang++')];ar_bin=[shutil.which('llvm-ar') or 'llvm-ar'];strip_bin=[str(hostbin/'strip')]
    flags=['-arch','arm64','-isysroot',sdk,'-I'+str(root/'userland/vulkan/compat')]
    meson_bin=shutil.which('meson') or 'meson';ninja_bin=shutil.which('ninja') or 'ninja'
    clc_out=root/'out/mesa-host-clc'
    clc_env=dict(os.environ)
    if Path('/usr/lib/llvm-15/bin/llvm-config').exists():
        clc_env['PATH']='/usr/lib/llvm-15/bin:'+clc_env['PATH']
    if not (clc_out/'src/compiler/clc/mesa_clc').exists():
        clc_cmd=[meson_bin,'setup',str(clc_out),str(mesa),'--buildtype=release','-Db_ndebug=true',
                 '-Dplatforms=','-Dgallium-drivers=panfrost','-Dvulkan-drivers=','-Dglx=disabled','-Degl=disabled',
                 '-Dgbm=disabled','-Dosmesa=false','-Dopengl=false','-Dgles1=disabled','-Dgles2=disabled',
                 '-Dllvm=enabled','-Dmesa-clc=enabled','-Dinstall-mesa-clc=true','-Dexpat=disabled',
                 '-Dxmlconfig=disabled','-Dzstd=disabled','-Dshader-cache=disabled','-Dvalgrind=disabled',
                 '-Dlibunwind=disabled','-Dbuild-tests=false']
        if (clc_out/'meson-private/coredata.dat').exists():clc_cmd.append('--reconfigure')
        with (root/'out/gles-host-clc-configure.log').open('w') as log:subprocess.run(clc_cmd,env=clc_env,stdout=log,stderr=subprocess.STDOUT,check=True)
        with (root/'out/gles-host-clc-build.log').open('w') as log:subprocess.run([ninja_bin,'-j4','-C',str(clc_out),'src/compiler/clc/mesa_clc','src/compiler/spirv/vtn_bindgen'],env=clc_env,stdout=log,stderr=subprocess.STDOUT,check=True)
    env=dict(os.environ,PATH=':'.join(map(str,[clc_out/'src/compiler/clc',clc_out/'src/compiler/spirv',hostbin]))+':'+os.environ['PATH'])
    pc_dir=root/'out/pkgconfig';pc_dir.mkdir(parents=True,exist_ok=True)
    (pc_dir/'zlib.pc').write_text('Name: zlib\nDescription: iOS SDK zlib\nVersion: 1.2.11\nLibs: -lz\nCflags:\n')
    env['PKG_CONFIG_LIBDIR']=str(pc_dir)
    env.pop('PKG_CONFIG_PATH',None)
    pkg_cfg=shutil.which('pkg-config') or 'false'
if is_darwin:
    pkg_cfg='false'
config.write_text(f'''[binaries]
c = {cc_bin!r}
cpp = {cxx_bin!r}
objc = {cc_bin!r}
ar = {ar_bin!r}
strip = {strip_bin!r}
pkg-config = {pkg_cfg!r}
cmake = 'false'
[host_machine]
system = 'darwin'
subsystem = 'ios'
cpu_family = 'aarch64'
cpu = 'arm64'
endian = 'little'
[properties]
needs_exe_wrapper = true
''')
cmd=[meson_bin,'setup']
if (out/'meson-private/coredata.dat').exists():cmd+=['--reconfigure','--clearcache']
cpp_flags=[*flags,'-fuse-cxa-atexit'] if is_darwin else [*flags,'-fuse-cxa-atexit','-stdlib=libc++','-isystem',sdk+'/usr/include/c++/v1']
cpp_link_flags=flags if is_darwin else [*flags,'-stdlib=libc++']
cmd += [str(out),str(mesa),'--cross-file',str(config),'--wrap-mode=nofallback','--buildtype=release','-Db_ndebug=true',
 '-Dc_args='+repr(flags),'-Dcpp_args='+repr(cpp_flags),'-Dobjc_args='+repr(flags),'-Dc_link_args='+repr(flags),'-Dcpp_link_args='+repr(cpp_link_flags),
 '-Dplatforms=','-Dgallium-drivers=panfrost,softpipe','-Dvulkan-drivers=','-Dglx=disabled','-Degl=disabled','-Dgbm=disabled',
 '-Dosmesa=true','-Dllvm=disabled','-Dshared-glapi=enabled','-Dgles1=disabled','-Dgles2=enabled','-Dopengl=true',
 '-Dzstd=disabled','-Dxmlconfig=disabled','-Dexpat=disabled','-Dshader-cache=disabled','-Dvalgrind=disabled',
 '-Dlibunwind=disabled','-Dglvnd=disabled','-Dvideo-codecs=','-Dtools=','-Dgallium-vdpau=disabled','-Dgallium-va=disabled',
 '-Dgallium-xa=disabled','-Dlmsensors=disabled','-Dbuild-tests=false','-Dmesa-clc=auto','-Dprecomp-compiler=system']
with (root/'out/gles-ios-configure.log').open('w') as log:subprocess.run(cmd,env=env,stdout=log,stderr=subprocess.STDOUT,check=True)
with (root/'out/gles-ios-build.log').open('w') as log:subprocess.run([ninja_bin,'-j4','-C',str(out),'src/gallium/targets/osmesa/libOSMesa.8.dylib'],env=env,stdout=log,stderr=subprocess.STDOUT,check=True)
stage=root/'out/gles-ios';stage.mkdir(exist_ok=True)
lib=stage/'libOSMesa.8.dylib';shutil.copy2(out/'src/gallium/targets/osmesa/libOSMesa.8.dylib',lib)
def _sign(target):
    if is_darwin:
        subprocess.run(['codesign','-s','-','-f',str(target)],check=True)
        subprocess.run(['codesign','--verify','--strict',str(target)],check=True)
    else:
        ldid=shutil.which('ldid')
        if ldid:subprocess.run([ldid,'-S',str(target)],check=True)
if is_darwin:
    subprocess.run(['xcrun','strip','-S','-x',str(lib)],check=True)
    subprocess.run(['install_name_tool','-id','/redwood/lib/libOSMesa.8.dylib',str(lib)],check=True)
else:
    subprocess.run([str(hostbin/'strip'),'-x',str(lib)],check=True)
    subprocess.run([str(hostbin/'install_name_tool'),'-id','/redwood/lib/libOSMesa.8.dylib',str(lib)],check=True)
_sign(lib)
if is_darwin:
    build=subprocess.check_output(['xcrun','vtool','-show-build',str(lib)],text=True)
    if 'platform IOS' not in build:raise SystemExit('OSMesa is not an iOS binary')
else:
    build=subprocess.check_output([str(hostbin/'otool'),'-l',str(lib)],text=True)
    if 'platform 2' not in build and 'LC_VERSION_MIN_IPHONEOS' not in build:raise SystemExit('OSMesa is not an iOS binary')
test=stage/'gles_render_test'
clang_cmd=['xcrun','clang'] if is_darwin else [str(hostbin/'xnu-clang')]
subprocess.run([*clang_cmd,*flags,'-O1','-Wall','-Wextra','-Werror','-I'+str(mesa/'include'),str(root/'tests/gles_render_test.c'),'-o',str(test)],check=True)
_sign(test)
if a.frontend:
 userland=root/'upstream/hakios-xnu-kernel/userland';src=userland/'src'
 nm_cmd=['nm','-gjU'] if is_darwin else [str(hostbin/'nm'),'-gjU']
 symbols=subprocess.check_output([*nm_cmd,str(lib)],text=True)
 exports=stage/'exported-gl.txt';exports.write_text(''.join(s[1:]+'\n' for s in symbols.splitlines() if s.startswith('_gl')))
 with (stage/'eagl_gen.h').open('w') as generated:
  subprocess.run([sys.executable,str(userland/'mkeagl.py'),str(src/'eagl_slots.txt'),str(mesa/'src/mapi/glapi/registry/gl.xml'),str(exports),str(src/'eagl.c')],stdout=generated,check=True)
 frontend=stage/'libhakios.gl.dylib'
 subprocess.run([*clang_cmd,*flags,'-O2','-dynamiclib','-install_name','/redwood/lib/libhakios.gl.dylib','-I'+str(stage),
  '-framework','CoreFoundation','-framework','IOKit','-framework','IOSurface','-lobjc',str(lib),'-o',str(frontend),str(src/'eagl.c'),str(src/'gl_osmesa.c')],check=True)
 _sign(frontend)
print('Built/signed GLES library and authored render test; hardware execution not yet qualified')
