#include "LuaTool.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

int LuaTool::CompileLua(const char* SrcPath, const char* OutPath)
{
    char cmd[2048];
    snprintf(cmd, sizeof(cmd),
        "/home/rocky/lua-5.3.5/src/luac -s -o \"%s\" \"%s\" 2>&1",
        OutPath, SrcPath);
    int rc = system(cmd);
    return rc == 0 ? 1 : -1;
}

int LuaTool::DecompileLua(const char* LuacPath, const char* OutPath)
{
    // input file ko temp dir mein copy karo, wine Z:\ paths ke saath yargi chalao, phir output move karo
    char cmd[2048];
    snprintf(cmd, sizeof(cmd),
        "rm -rf /tmp/yargi_in /tmp/yargi_out && mkdir -p /tmp/yargi_in /tmp/yargi_out && "
        "cp \"%s\" /tmp/yargi_in/ && "
        "WINEDEBUG=-all wine ~/yargi.exe decompile -i \"Z:\\\\tmp\\\\yargi_in\" -o \"Z:\\\\tmp\\\\yargi_out\" --jobs 1 >/dev/null 2>&1 && "
        "OUTF=$(find /tmp/yargi_out -type f | head -n 1) && cp \"$OUTF\" \"%s\"",
        LuacPath, OutPath);
    int rc = system(cmd);
    return rc == 0 ? 1 : -1;
}
