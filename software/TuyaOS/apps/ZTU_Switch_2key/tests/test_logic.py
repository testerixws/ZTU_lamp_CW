"""Exercise the actual firmware C logic on Windows using Clang and lld-link."""
import ctypes as ct
from pathlib import Path
import tempfile
import subprocess
import shutil
import itertools

root = Path(__file__).resolve().parents[1]
bin_dir = next((p.parent for p in Path("C:/Espressif/tools/esp-clang").glob("*/esp-clang/bin/lld-link.exe")), None)
def tool(name):
    return bin_dir / (name+".exe") if bin_dir else shutil.which(name)

with tempfile.TemporaryDirectory() as work:
    (Path(work)/"uart.h").touch()
    src = Path(work)/"test.c"
    src.write_text("""
#include "ts2_logic.h"
#include "runtime.c"
#include "led_io.c"
__declspec(dllexport) int command(ts2_channel_t *c, unsigned char ep, unsigned char cmd) {
    return ts2_command(c, ep, cmd);
}
__declspec(dllexport) void mode(ts2_channel_t *c, unsigned char d) {ts2_mode(c,d);}
""", encoding="ascii")
    subprocess.run([tool("clang"),"--target=x86_64-pc-windows-msvc","-I",work,"-I",root/"src","-I",root/"tests","-O2",
                    "-Wall","-Werror","-c",src,"-o","test.obj"], cwd=work,check=True)
    subprocess.run([tool("lld-link"),"/dll","/noentry","/nodefaultlib","/out:test.dll","test.obj"],
                   cwd=work,check=True)
    lib = ct.CDLL(str(Path(work)/"test.dll"))
    lib.command.argtypes = [ct.c_void_p,ct.c_ubyte,ct.c_ubyte]
    lib.mode.argtypes = [ct.c_void_p,ct.c_ubyte]
    lib.mode.restype = None
    try:
        result = lib.io_test()
        if result:
            raise AssertionError(f"IO test failed at tests/led_io.c line {result}")
        print("LED, key and relay isolation checks passed")
        cases = 0
        for ep,on,mode,cmd in itertools.product((1,2),range(2),range(2),range(3)):
            c = (ct.c_ubyte*6)(1,1,1,1,1,1)
            i = (ep-1)*3
            c[i:i+3] = [on,0,on]
            lib.mode(ct.byref(c,i),mode)
            assert c[i:i+3] == [on,mode,on or mode]
            result = lib.command(c,ep,cmd)
            expected = 1-on if cmd==2 else cmd
            assert result == (expected if mode else -1)
            assert c[i:i+3] == [expected,mode,expected or mode]
            lib.mode(ct.byref(c,i),0)
            assert c[i:i+3] == [expected,0,expected]
            assert c[3-i:6-i] == [1,1,1]
            cases += 1
        for ep,cmd in [(0,1),(3,0),(4,2),(255,2),(1,3),(2,255)]:
            before = bytes(c)
            assert lib.command(c,ep,cmd) == -1 and bytes(c)==before
            cases += 1
        print(cases,"C logic cases passed")
        result = lib.runtime_test()
        if result:
            raise AssertionError(f"Runtime scenario failed at tests/runtime.c line {result}")
        print("Key, binding, timing and persistence scenarios passed")
    finally:
        import _ctypes
        _ctypes.FreeLibrary(lib._handle)
