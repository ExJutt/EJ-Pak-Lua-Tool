#include "Packer.h"
#include "../Core/Cred/CredsManager.h"
#include "../EntryPoint/Handler/PakHandler.hpp"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <deque>
#include <string>
#include <algorithm>
#include <dirent.h>
#include <sys/stat.h>

#if !defined(NO_ZLIB)
#include <zlib/include/zlib.h>
#endif

#if !defined(NO_ZSTD)
#include <zstd/include/zstd.h>
#endif

extern CredsManager* Cred_Manager;

static void WriteZeros(FILE* f, size_t n)
{
    static const uint8_t z[16] = {0};
    while (n > 0)
    {
        size_t c = n > 16 ? 16 : n;
        fwrite(z, 1, c, f);
        n -= c;
    }
}

static void AlignFilePos(FILE* f, size_t align)
{
    if (!f || align <= 1) return;
    long long pos = ftell(f);
    if (pos < 0) return;
    size_t rem = (size_t)pos % align;
    if (rem) WriteZeros(f, align - rem);
}

static int ReadWholeFile(const char* path, C_Array<uint8_t>* out)
{
    FILE* f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 0) { fclose(f); return -2; }
    out->reserve((size_t)sz);
    out->resize((size_t)sz);
    if (sz > 0 && fread(out->data(), 1, (size_t)sz, f) != (size_t)sz)
    {
        fclose(f);
        return -3;
    }
    fclose(f);
    return 1;
}

static void ScanDirRecursive(const std::string& base, const std::string& rel,
                             std::vector<std::string>& out)
{
    std::string full = rel.empty() ? base : (base + "/" + rel);
    DIR* d = opendir(full.c_str());
    if (!d) return;
    struct dirent* e;
    while ((e = readdir(d)) != nullptr)
    {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
        std::string childRel = rel.empty() ? std::string(e->d_name) : (rel + "/" + e->d_name);
        std::string childFull = base + "/" + childRel;
        struct stat st;
        if (stat(childFull.c_str(), &st) == 0 && S_ISDIR(st.st_mode))
        {
            ScanDirRecursive(base, childRel, out);
        }
        else
        {
            out.push_back(childRel);
        }
    }
    closedir(d);
}

static std::string ToLowerStr(std::string s)
{
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}

static int GetIndexAesKeyLocal(PakManager* PM, C_Array<uint8_t>* Key, C_Array<uint8_t>* IV)
{
    auto info = PM->GetPakFileInfo();
    RSA_Data* rsa = (RSA_Data*)Utils::Memory::AllocMem(sizeof(RSA_Data));
    Cred_Manager->Init_Index_RSA_Data(rsa);

    C_Array<uint8_t> d1;
    d1.assign(info->EncryptionData.IndexKey_Data, sizeof(info->EncryptionData.IndexKey_Data));
    int s1 = Cred_Manager->GenerateKey(rsa, &d1, Key);

    C_Array<uint8_t> d2;
    d2.assign(info->EncryptionData.IndexIV_Data, sizeof(info->EncryptionData.IndexIV_Data));
    int s2 = Cred_Manager->GenerateKey(rsa, &d2, IV);

    Utils::Memory::FreeMem(rsa);
    return (s1 == 1 && s2 == 1) ? 1 : -1;
}

static int SerializePakEntry(const PakFileInfo& fi, PakInfoHeader* Header,
                             C_Array<uint8_t>* Out)
{
    const PakEntry& e = fi.entry;

    if (Offsets::Game_ID != GameID::PUBGM_CN &&
        Header->Version < (int)PakFile_Version::IndexTextSection)
    {
        int32_t nameLen = fi.FileMeta.NameLength;
        Out->append((uint8_t*)&nameLen, sizeof(nameLen));
        if (nameLen > 0 && fi.FileMeta.Name)
            Out->append((uint8_t*)fi.FileMeta.Name, (size_t)nameLen);
    }

    Out->append((uint8_t*)e.Hash, 20);
    Out->append((uint8_t*)&e.Offset, sizeof(e.Offset));
    Out->append((uint8_t*)&e.Size, sizeof(e.Size));
    Out->append((uint8_t*)&e.CompressionMethod, sizeof(e.CompressionMethod));
    Out->append((uint8_t*)&e.CompressedSize, sizeof(e.CompressedSize));
    Out->append((uint8_t*)&e.u_00, 1);
    Out->append((uint8_t*)e.ContentHash, 20);

    if (e.CompressionMethod != (int)CompressionFlags::COMPRESS_None)
    {
        int32_t bc = e.CompressionBlocks.size;
        Out->append((uint8_t*)&bc, sizeof(bc));
        if (bc > 0 && e.CompressionBlocks.Data)
            Out->append((uint8_t*)e.CompressionBlocks.Data,
                        (size_t)bc * sizeof(PakCompressedBlock));
    }

    if (Header->Version >= (int)PakFile_Version::MultiCompression)
    {
        Out->append((uint8_t*)&e.CompressionBlockSize, sizeof(e.CompressionBlockSize));
        Out->append((uint8_t*)&e.bEncrypted, 1);
    }

    if (Header->Version >= (int)PakFile_Version::MultipleEncryption)
    {
        if (Offsets::Game_ID != GameID::PUBGM_LITE)
            Out->append((uint8_t*)&e.EncryptionFlag, sizeof(e.EncryptionFlag));
    }

    if (Header->Version >= (int)PakFile_Version::BlockDynEncryption)
        Out->append((uint8_t*)&e.EncryptionKeyID, sizeof(e.EncryptionKeyID));

    return 1;
}

int Packer::CompressBlock(CompressionFlags Flag, C_Array<uint8_t>* In,
                          C_Array<uint8_t>* Out, C_Array<uint8_t>* Dict)
{
    Out->resize(0);
    if (!In) return -1;

    if (Flag == CompressionFlags::COMPRESS_None)
    {
        Out->assign(In->data(), In->size());
        return 1;
    }

    if (Flag == CompressionFlags::COMPRESS_ZLIB)
    {
#if !defined(NO_ZLIB)
        uLongf bound = compressBound((uLong)In->size()) + 64;
        Out->reserve(bound);
        Out->resize(bound);
        z_stream st = {};
        if (deflateInit2(&st, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 15, 8, Z_DEFAULT_STRATEGY) != Z_OK)
            return -2;
        st.next_in = In->data();
        st.avail_in = (uInt)In->size();
        st.next_out = Out->data();
        st.avail_out = (uInt)bound;
        int r = deflate(&st, Z_FINISH);
        size_t total = st.total_out;
        deflateEnd(&st);
        if (r != Z_STREAM_END) return -3;
        Out->resize(total);
        return 1;
#else
        return -403;
#endif
    }

    if (Flag == CompressionFlags::COMPRESS_ZSTD || Flag == CompressionFlags::COMPRESS_ZSTDDICT)
    {
#if !defined(NO_ZSTD)
        size_t bound = ZSTD_compressBound(In->size()) + 64;
        Out->reserve(bound);
        Out->resize(bound);
        size_t res = 0;
        if (Flag == CompressionFlags::COMPRESS_ZSTDDICT)
        {
            if (!Dict || Dict->size() < 8) return -4;
            ZSTD_CCtx* cctx = ZSTD_createCCtx();
            res = ZSTD_compress_usingDict(cctx, Out->data(), bound,
                                          In->data(), In->size(),
                                          Dict->data(), Dict->size(),
                                          ZSTD_CLEVEL_DEFAULT);
            ZSTD_freeCCtx(cctx);
        }
        else
        {
            res = ZSTD_compress(Out->data(), bound, In->data(), In->size(), ZSTD_CLEVEL_DEFAULT);
        }
        if (ZSTD_isError(res)) return -5;
        Out->resize(res);
        return 1;
#else
        return -403;
#endif
    }

    return -6;
}

int Packer::EncryptPH2Reverse(PakManager* PM, PakFileInfo* FI,
                              size_t FilePos, C_Array<uint8_t>* Mem)
{
    return 1;
}

int Packer::EncryptBlockReverse(PakManager* PM, PakFileInfo* FI,
                                C_Array<uint8_t>* Block)
{
    auto Method = PM->GetBlockEncryptionMethod(&FI->entry);
    switch (Method)
    {
    case InternalEncryptionFlags::XOR:
        Utils::Misc::XORBuffers(Block->data(), Block->size(),
            Offsets::EntryBlock::XORKey.data(), Offsets::EntryBlock::XORKey.size());
        return 1;

    case InternalEncryptionFlags::SP:
    {
        uint8_t* d = Block->data();
        size_t sz = Block->size();
        if (sz < 8) return 1;
        uint32_t* di = (uint32_t*)d;
        for (size_t i = (sz / 4) - 1; i >= 1; --i)
            di[i] ^= di[i - 1];
        d[0] ^= Offsets::EntryBlock::SPKey[(sz + 0) & 3];
        d[1] ^= Offsets::EntryBlock::SPKey[(sz + 1) & 3];
        d[2] ^= Offsets::EntryBlock::SPKey[(sz + 2) & 3];
        d[3] ^= Offsets::EntryBlock::SPKey[(sz - 1) & 3];
        return 1;
    }

    case InternalEncryptionFlags::SM4:
    {
        C_Array<uint8_t> Key;
        int st = Cred_Manager->GenerateBlockKeySM4(
            FI->FileMeta.Name, FI->FileMeta.NameLength,
            &Key, (EntryEncryptionFlag)FI->entry.EncryptionFlag);
        if (st != 1) return -1;
        SM4::Encrypt(Block->data(), Block->size(), Block->data(), Key.data());
        return 1;
    }

    case InternalEncryptionFlags::DYN:
    {
        C_Array<uint8_t> Key;
        int st = Cred_Manager->GenerateDynKey(FI->entry.EncryptionKeyID, &Key);
        if (st != 1) return -1;
        SM4::Encrypt(Block->data(), Block->size(), Block->data(), Key.data());
        return 1;
    }

    default:
        return 1;
    }
}

int Packer::RepackPakFile(const char* OrigPakPath,
                          const char* OverrideDir,
                          const char* OutPakPath)
{
    FILE* In = fopen(OrigPakPath, "rb");
    if (!In) return -1;

    PakManager* PM = new PakManager();
    PakLoadData Load(PM);
    if (PakHandler::LoadPakFile(In, &Load) != 1)
    {
        fclose(In);
        return -2;
    }

    PakInfoHeader* header = &PM->GetPakFileInfo()->Header;
    long long origFileSize = PM->GetSize();
    uint64_t origIndexOffset = header->IndexOffset;
    uint64_t origIndexSize = header->IndexSize;

    std::deque<std::string> pathPool;
    uint64_t textSectionSize = 0;

    if (Load.TextSection != NULL)
    {
        uint8_t* ts = Load.TextSection;
        size_t pos = 0;
        uint64_t dirCount = 0;
        memcpy(&dirCount, ts + pos, sizeof(dirCount));
        pos += sizeof(dirCount);

        for (uint64_t di = 0; di < dirCount; ++di)
        {
            EntryDirInfo dinfo = {};
            int dsz = dinfo.Parse(ts + pos);
            if (dsz <= 0) break;
            pos += (size_t)dsz;

            for (int64_t fiIdx = 0; fiIdx < dinfo.FileCount; ++fiIdx)
            {
                FileData fdata = {};
                int fsz = fdata.Parse(ts + pos, header);
                if (fsz <= 0) break;
                pos += (size_t)fsz;

                if (fdata.DataIndex >= 0 && (uint32_t)fdata.DataIndex < Load.IndexEntries.size())
                {
                    std::string full;
                    if (Load.IndexHeader.bIsMiniPak && Load.IndexHeader.MountPoint)
                        full += Load.IndexHeader.MountPoint;
                    if (dinfo.NameLength > 0 && dinfo.Name)
                        full += std::string(dinfo.Name, (size_t)dinfo.NameLength);
                    if (fdata.NameLength > 0 && fdata.Name)
                        full += std::string(fdata.Name, (size_t)fdata.NameLength);

                    pathPool.push_back(full);
                    auto& fi = Load.IndexEntries.data()[fdata.DataIndex];
                    fi.FileMeta.Name = (char*)pathPool.back().c_str();
                    fi.FileMeta.NameLength = (int32_t)pathPool.back().size();
                    fi.FileMeta.DataIndex = fdata.DataIndex;
                }
            }
        }
        textSectionSize = pos;
    }

    std::vector<std::string> overrideRels;
    ScanDirRecursive(OverrideDir, "", overrideRels);

    std::vector<int> modifiedIndices;
    std::vector<std::string> modifiedFullPaths;

    for (const auto& rel : overrideRels)
    {
        std::string relLower = ToLowerStr(rel);
        std::string fullPath = std::string(OverrideDir) + "/" + rel;
        bool matched = false;

        for (size_t i = 0; i < Load.IndexEntries.size(); ++i)
        {
            auto& fi = Load.IndexEntries.data()[i];
            if (!fi.FileMeta.Name) continue;
            std::string target = ToLowerStr(std::string(fi.FileMeta.Name, (size_t)fi.FileMeta.NameLength));
            if (target == relLower ||
                (target.size() > relLower.size() &&
                 target.compare(target.size() - relLower.size(), relLower.size(), relLower) == 0) ||
                target.find(relLower) != std::string::npos)
            {
                modifiedIndices.push_back((int)i);
                modifiedFullPaths.push_back(fullPath);
                matched = true;
                break;
            }
        }
        (void)matched;
    }

    FILE* Out = fopen(OutPakPath, "wb");
    if (!Out)
    {
        fclose(In);
        return -3;
    }

    char copyBuf[65536];
    uint64_t remCopy = origIndexOffset;
    fseek(In, 0, SEEK_SET);
    while (remCopy > 0)
    {
        size_t chunk = remCopy > sizeof(copyBuf) ? sizeof(copyBuf) : (size_t)remCopy;
        if (fread(copyBuf, 1, chunk, In) != chunk) break;
        fwrite(copyBuf, 1, chunk, Out);
        remCopy -= chunk;
    }
    AlignFilePos(Out, 16);

    std::vector<PakCompressedBlock*> allocatedBlocks;

    for (size_t m = 0; m < modifiedIndices.size(); ++m)
    {
        int idx = modifiedIndices[m];
        PakFileInfo* fi = &Load.IndexEntries.data()[idx];

        C_Array<uint8_t> newData;
        if (ReadWholeFile(modifiedFullPaths[m].c_str(), &newData) != 1)
            continue;

        int origMethod = fi->entry.CompressionMethod & (int)CompressionFlags::COMPRESS_MAX;
        int compMethod = origMethod;
        if (compMethod == (int)CompressionFlags::COMPRESS_OODLELZ)
            compMethod = (int)CompressionFlags::COMPRESS_ZLIB;
        if (compMethod < 0 || compMethod > (int)CompressionFlags::COMPRESS_MAX)
            compMethod = (int)CompressionFlags::COMPRESS_ZLIB;

        uint8_t origEncrypted = fi->entry.bEncrypted;
        uint32_t origEncFlag = fi->entry.EncryptionFlag;
        int32_t origKeyId = fi->entry.EncryptionKeyID;
        uint32_t origBlockSize = fi->entry.CompressionBlockSize;

        if (compMethod == (int)CompressionFlags::COMPRESS_None)
        {
            fi->entry.CompressionMethod = compMethod;
            fi->entry.bEncrypted = 0;
            fi->entry.EncryptionFlag = 0;
            fi->entry.EncryptionKeyID = -1;
            fi->entry.CompressionBlocks.size = 0;
            fi->entry.CompressionBlocks.Data = NULL;

            long long pos = ftell(Out);
            fi->entry.Offset = (int64_t)pos - Offsets::IndexData::NonCompressedFileContent;
            fi->entry.Size = (int64_t)newData.size();
            fi->entry.CompressedSize = (uint64_t)newData.size();
            fi->entry.CompressionBlockSize = 0;

            if (newData.size() > 0)
                fwrite(newData.data(), 1, newData.size(), Out);

            SHA1::Hash(newData.data(), newData.size(), fi->entry.Hash);
            SHA1::Hash(newData.data(), newData.size(), fi->entry.ContentHash);
            AlignFilePos(Out, 16);
        }
        else
        {
            uint32_t blockSize = origBlockSize;
            if (blockSize == 0 || blockSize > (uint32_t)Offsets::MaxCompressedBlockSize)
                blockSize = (uint32_t)Offsets::MaxCompressedBlockSize;

            size_t total = newData.size();
            size_t numBlocks = total == 0 ? 0 : ((total + blockSize - 1) / blockSize);

            std::vector<PakCompressedBlock> logicalBlocks;
            logicalBlocks.resize(numBlocks);

            uint64_t entryDiskStart = (uint64_t)ftell(Out);

            for (size_t b = 0; b < numBlocks; ++b)
            {
                size_t off = b * (size_t)blockSize;
                size_t clen = std::min((size_t)blockSize, total - off);

                C_Array<uint8_t> chunk;
                chunk.assign(newData.data() + off, clen);
                EncryptPH2Reverse(PM, fi, off, &chunk);

                C_Array<uint8_t> comp;
                if (CompressBlock((CompressionFlags)compMethod, &chunk, &comp,
                                  &Load.IndexHeader.CompressionDictionary) != 1)
                {
                    comp.assign(chunk.data(), chunk.size());
                    compMethod = (int)CompressionFlags::COMPRESS_None;
                }

                fi->entry.CompressionMethod = compMethod;
                fi->entry.bEncrypted = origEncrypted;
                fi->entry.EncryptionFlag = origEncFlag;
                fi->entry.EncryptionKeyID = origKeyId;
                fi->entry.CompressionBlockSize = blockSize;

                size_t rawCompSize = comp.size();
                uint64_t startPos = (uint64_t)ftell(Out);

                if (origEncrypted)
                {
                    size_t aligned = (rawCompSize + 15) & ~15u;
                    comp.resize(aligned);
                    EncryptBlockReverse(PM, fi, &comp);
                    logicalBlocks[b].CompressedStart = (int64_t)startPos;
                    logicalBlocks[b].CompressedEnd = (int64_t)(startPos + rawCompSize);
                    if (aligned > 0)
                        fwrite(comp.data(), 1, aligned, Out);
                }
                else
                {
                    logicalBlocks[b].CompressedStart = (int64_t)startPos;
                    logicalBlocks[b].CompressedEnd = (int64_t)(startPos + rawCompSize);
                    if (rawCompSize > 0)
                        fwrite(comp.data(), 1, rawCompSize, Out);
                }
                AlignFilePos(Out, 16);
            }

            fi->entry.CompressionMethod = compMethod;
            fi->entry.bEncrypted = origEncrypted;
            fi->entry.EncryptionFlag = origEncFlag;
            fi->entry.EncryptionKeyID = origKeyId;
            fi->entry.CompressionBlockSize = blockSize;
            fi->entry.Offset = (int64_t)entryDiskStart;
            fi->entry.Size = (int64_t)total;
            fi->entry.CompressedSize = (uint64_t)((uint64_t)ftell(Out) - entryDiskStart);

            if (numBlocks > 0)
            {
                PakCompressedBlock* permBlocks = new PakCompressedBlock[numBlocks];
                fi->entry.CompressionBlocks.size = (int32_t)numBlocks;
                fi->entry.CompressionBlocks.Data = permBlocks;

                C_Array<int> physIds;
                PM->GetBlockIndices(&fi->entry, &physIds, true);

                for (size_t k = 0; k < numBlocks; ++k)
                {
                    int slot = (k < physIds.size()) ? physIds[k] : (int)k;
                    permBlocks[slot] = logicalBlocks[k];
                }
                allocatedBlocks.push_back(permBlocks);
            }
            else
            {
                fi->entry.CompressionBlocks.size = 0;
                fi->entry.CompressionBlocks.Data = NULL;
            }

            SHA1::Hash(newData.data(), newData.size(), fi->entry.Hash);
            SHA1::Hash(newData.data(), newData.size(), fi->entry.ContentHash);
        }
    }

    C_Array<uint8_t> newIndexData;
    size_t prefixLen = (size_t)(Load.IndexHeader.FileEntryList - Load.IndexData.data());
    newIndexData.reserve(Load.IndexData.size() + textSectionSize + 4096);
    newIndexData.append(Load.IndexData.data(), prefixLen);

    for (size_t i = 0; i < Load.IndexEntries.size(); ++i)
        SerializePakEntry(Load.IndexEntries.data()[i], header, &newIndexData);

    if (Load.TextSection != NULL && textSectionSize > 0)
        newIndexData.append(Load.TextSection, (size_t)textSectionSize);

    PakInfoHeader newHeader = *header;
    uint64_t newIndexOffset = (uint64_t)ftell(Out);
    newHeader.IndexOffset = newIndexOffset;

    C_Array<uint8_t> indexOut;
    indexOut.reserve(newIndexData.size() + 64);
    indexOut.assign(newIndexData.data(), newIndexData.size());

    if (newHeader.bEncryptedIndex == 1)
    {
        if (newHeader.Version < (int)PakFile_Version::IndexAESEncryption ||
            Offsets::Game_ID == GameID::PUBGM_CN)
        {
            Utils::Misc::XORBuffers(indexOut.data(), indexOut.size(),
                Offsets::IndexData::XORKey.data(), Offsets::IndexData::XORKey.size());
            newHeader.IndexSize = indexOut.size();
        }
        else
        {
            C_Array<uint8_t> key, iv;
            if (GetIndexAesKeyLocal(PM, &key, &iv) == 1)
            {
                indexOut.reserve(indexOut.size() + 64);
                auto encLen = AES::EncryptBuffer_CBC(indexOut.data(), indexOut.size(),
                                                     key.data(), iv.data());
                if (encLen > 0)
                {
                    indexOut.resize(encLen);
                    newHeader.IndexSize = encLen;
                }
                else
                {
                    newHeader.IndexSize = indexOut.size();
                }
            }
            else
            {
                newHeader.IndexSize = indexOut.size();
            }
        }
    }
    else
    {
        newHeader.IndexSize = indexOut.size();
    }

    SHA1::Hash(newIndexData.data(), newIndexData.size(), newHeader.IndexHash);

    {
        C_Array<unsigned int> hk;
        hk.reserve(Offsets::Header::Z_Field_Count);
        hk.resize(Offsets::Header::Z_Field_Count);
        ZUC::GenerateKeyArray(Offsets::Header::Z_Fields_Key.data(),
                              Offsets::Header::Z_Fields_IV.data(),
                              hk.data(), hk.capacity());

        newHeader.IndexOffset ^= CON_INTS(hk[(int)Offsets::Header::Keys.IndexOffset],
            hk[(int)Offsets::Header::Keys.IndexOffset + 1], uint64_t);
        newHeader.IndexSize ^= CON_INTS(hk[(int)Offsets::Header::Keys.IndexSize],
            hk[(int)Offsets::Header::Keys.IndexSize + 1], uint64_t);

        if (newHeader.Version > (int)PakFile_Version::IndexXOREncryption)
            newHeader.bEncryptedIndex ^= *(uint8_t*)(&hk[(int)Offsets::Header::Keys.bEncryptedIndex]);

        if (newHeader.Version >= (int)PakFile_Version::IndexHashEncryption)
        {
            for (size_t i = 0; i < sizeof(newHeader.IndexHash) / 4; ++i)
                ((unsigned int*)newHeader.IndexHash)[i] ^= hk[(int)Offsets::Header::Keys.IndexHash[0] + (int)i];
        }
    }

    if (indexOut.size() > 0)
        fwrite(indexOut.data(), 1, indexOut.size(), Out);

    uint64_t origTrailingStart = origIndexOffset + origIndexSize;
    uint64_t origHeaderStart = (uint64_t)origFileSize - sizeof(PakInfoHeader);
    uint64_t trailingSize = (origHeaderStart > origTrailingStart) ? (origHeaderStart - origTrailingStart) : 0;
    if (trailingSize > 0)
    {
        C_Array<uint8_t> trailing;
        trailing.resize((size_t)trailingSize);
        fseek(In, (long)origTrailingStart, SEEK_SET);
        if (fread(trailing.data(), 1, (size_t)trailingSize, In) == (size_t)trailingSize)
            fwrite(trailing.data(), 1, (size_t)trailingSize, Out);
    }

    fwrite(&newHeader, 1, sizeof(PakInfoHeader), Out);

    fclose(Out);
    fclose(In);

    for (auto* p : allocatedBlocks) delete[] p;
    delete PM;
    return 1;
}
