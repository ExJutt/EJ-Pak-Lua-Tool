#pragma once
#include "../pch.h"
#include "../Unpacker/UnPacker.h"

class PakHandler
{
public:
    static int LoadPakFile(FILE* _PakFile, PakLoadData* _LoadData);
    static int UnPackPakFile(const char* _PakFilePath);
};
