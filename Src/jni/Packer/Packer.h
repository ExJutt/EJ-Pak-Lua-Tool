#pragma once
#include "../pch.h"
#include "../EntryPoint/Handler/Stucture.h"

struct PackEntryInput
{
    const char* RelPath;
    C_Array<uint8_t>* Data;
    int32_t CompressionMethod;
    uint32_t CompressionBlockSize;
    uint8_t bEncrypted;
    uint32_t EncryptionFlag;
    int32_t EncryptionKeyID;
};

class Packer
{
private:
    static int CompressBlock(
        CompressionFlags Flag,
        C_Array<uint8_t>* In,
        C_Array<uint8_t>* Out,
        C_Array<uint8_t>* Dict
    );

    static int EncryptBlockReverse(
        PakManager* PM,
        PakFileInfo* FI,
        C_Array<uint8_t>* Block
    );

    static int EncryptPH2Reverse(
        PakManager* PM,
        PakFileInfo* FI,
        size_t FilePos,
        C_Array<uint8_t>* Mem
    );

public:
    static int RepackPakFile(
        const char* OrigPakPath,
        const char* OverrideDir,
        const char* OutPakPath
    );
};
