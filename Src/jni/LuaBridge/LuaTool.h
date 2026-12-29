#pragma once
#include "../pch.h"

class LuaTool
{
public:
    static int CompileLua(const char* SrcPath, const char* OutPath);
    static int DecompileLua(const char* LuacPath, const char* OutPath);
};
