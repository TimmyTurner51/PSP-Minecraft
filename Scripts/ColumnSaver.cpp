#include "ColumnSaver.h"
#include "ChunkColumn.h"
#include "LaunchDir.h"

#include <Aurora/Utils/Logger.h>

#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <zlib.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>

namespace
{
    enum { kSlots = 2, kPathLen = 256 };
    // deflate at windowBits 12 / memLevel 5 asks for about 40 KB in five allocations; 64 KB leaves
    // room for a zlib that sizes its pending buffer more generously.
    enum { kArenaBytes = 64 * 1024, kOutBytes = 8 * 1024 };
    enum { kWorkerPriority = 40, kWorkerStack = 32 * 1024 };
    enum JobState { kFree = 0, kQueued, kWriting, kDone };

    struct Job
    {
        volatile int state;
        ChunkColumn* col;
        char path[kPathLen];
        int seed;
        int stamp;
        unsigned int seq;
        bool ok;
    };

    Job gJobs[kSlots];
    unsigned int gSeq = 0;

    // One load in flight. The main thread allocated `col`; the worker only fills its arrays.
    struct LoadJob
    {
        volatile int state;
        ChunkColumn* col;
        char path[kPathLen];
        int seed;
        int stamp;
        bool ok;
    };
    LoadJob gLoad;

    SceUID gThread = -1;
    SceUID gWorkSema = -1;
    volatile bool gStop = false;
    volatile unsigned int gSavesDone = 0;
    volatile unsigned int gSavesFailed = 0;
    volatile unsigned int gWorkerUs = 0;
    // Where the last failed write stopped (see FailStage) and the sce/zlib code it got.
    volatile int gLastFailStage = 0;
    volatile int gLastFailCode = 0;
    char gLastFailPath[kPathLen];
    enum FailStage { kFailNone = 0, kFailDeflateInit, kFailOpen, kFailDeflate, kFailWrite, kFailFinish, kFailChdir };

    // The main thread's folder, copied before the worker starts. sceIo keeps a working directory
    // per thread, and a thread that has never called sceIoChdir gets SCE_KERNEL_ERROR_NOCWD
    // (0x8002032c) from sceIoOpen -- on the console, even for an absolute path. PPSSPP does not
    // enforce that, which is why the same writes succeeded there.
    char gCwd[kPathLen];

    // Worker-only. The main thread never reads or writes these.
    unsigned char gArena[kArenaBytes] __attribute__((aligned(16)));
    unsigned int gArenaUsed = 0;
    unsigned char gOut[kOutBytes] __attribute__((aligned(64)));

    voidpf ArenaAlloc(voidpf, uInt items, uInt size)
    {
        unsigned int bytes = ((unsigned int)items * (unsigned int)size + 15u) & ~15u;
        if(gArenaUsed + bytes > (unsigned int)kArenaBytes)
            return Z_NULL;
        void* p = gArena + gArenaUsed;
        gArenaUsed += bytes;
        return p;
    }

    void ArenaFree(voidpf, voidpf)
    {
        // Everything is handed back at once when the job ends.
    }

    bool WriteAll(SceUID fd, const unsigned char* data, int len)
    {
        while(len > 0)
        {
            int n = sceIoWrite(fd, data, len);
            if(n <= 0)
            {
                gLastFailStage = kFailWrite;
                gLastFailCode = n;
                return false;
            }
            data += n;
            len -= n;
        }
        return true;
    }

    bool FlushOut(z_stream& zs, SceUID fd)
    {
        const int have = kOutBytes - (int)zs.avail_out;
        if(have > 0 && !WriteAll(fd, gOut, have))
            return false;
        zs.next_out = gOut;
        zs.avail_out = kOutBytes;
        return true;
    }

    bool WriteColumn(const Job& job)
    {
        const ChunkColumn* col = job.col;
        if(col == 0)
            return false;

        gArenaUsed = 0;
        z_stream zs;
        memset(&zs, 0, sizeof(zs));
        zs.zalloc = ArenaAlloc;
        zs.zfree = ArenaFree;
        // Level 1 as before; windowBits 12 + 16 is a 4 KB window inside a gzip member.
        int zr = deflateInit2(&zs, 1, Z_DEFLATED, 12 + 16, 5, Z_DEFAULT_STRATEGY);
        if(zr != Z_OK)
        {
            gLastFailStage = kFailDeflateInit;
            gLastFailCode = zr;
            return false;
        }

        SceUID fd = sceIoOpen(job.path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
        if(fd < 0)
        {
            gLastFailStage = kFailOpen;
            gLastFailCode = fd;
            strncpy(gLastFailPath, job.path, kPathLen - 1);
            gLastFailPath[kPathLen - 1] = 0;
            deflateEnd(&zs);
            return false;
        }

        // Exactly what SaveColumnFile writes with gzwrite: eight native ints, then the two arrays.
        int header[8];
        header[0] = 0x3343484C; // LHC3
        header[1] = job.seed;
        header[2] = job.stamp;
        header[3] = col->cx;
        header[4] = col->cz;
        header[5] = col->chunkSize;
        header[6] = col->height;
        // A column is only ever queued for saving once it is generated, so an unstamped version
        // means this build generated it and the stamp was missed -- not that it is old terrain.
        // Writing 1 here used to label the spawn 3x3 as pre-rework, and every neighbour then
        // eased its heights toward "old" terrain that was in fact brand new.
        header[7] = col->fileGenVersion > 0 ? col->fileGenVersion : kTerrainGenVersion;

        static const block_t kZeroBlocks[256] = {0};
        static const block_settings_t kZeroSettings[256] = {0};
        auto deflateChunk = [&](const unsigned char* data, unsigned int len) -> bool
        {
            zs.next_in = (Bytef*)data;
            zs.avail_in = len;
            while(zs.avail_in > 0)
            {
                int r = deflate(&zs, Z_NO_FLUSH);
                if(r != Z_OK && r != Z_BUF_ERROR)
                {
                    gLastFailStage = kFailDeflate;
                    gLastFailCode = r;
                    return false;
                }
                if(zs.avail_out == 0 && !FlushOut(zs, fd))
                    return false;
            }
            return true;
        };

        zs.next_out = gOut;
        zs.avail_out = kOutBytes;
        bool ok = deflateChunk((const unsigned char*)header, sizeof(header));
        // LHC3 layout: blocks[lx + y*16 + lz*16*height], then settings[...].
        // Each ChunkSection stores lx | (ly<<4) | (lz<<8), so (lz, sy) is 256 contiguous cells.
        for(int lz = 0; lz < col->chunkSize && ok; lz++)
        {
            for(int sy = 0; sy < col->sectionCount && ok; sy++)
            {
                int rows = col->height - (sy << 4);
                if(rows > 16) rows = 16;
                if(rows <= 0) break;
                const ChunkSection* s = col->sections[sy];
                const block_t* src = s ? (s->blocks + (lz << 8)) : kZeroBlocks;
                ok = deflateChunk((const unsigned char*)src, (unsigned int)(rows * 16) * sizeof(block_t));
            }
        }
        for(int lz = 0; lz < col->chunkSize && ok; lz++)
        {
            for(int sy = 0; sy < col->sectionCount && ok; sy++)
            {
                int rows = col->height - (sy << 4);
                if(rows > 16) rows = 16;
                if(rows <= 0) break;
                const ChunkSection* s = col->sections[sy];
                const block_settings_t* src = s ? (s->settings + (lz << 8)) : kZeroSettings;
                ok = deflateChunk((const unsigned char*)src, (unsigned int)(rows * 16) * sizeof(block_settings_t));
            }
        }
        while(ok)
        {
            int r = deflate(&zs, Z_FINISH);
            if(r == Z_STREAM_END)
            {
                ok = FlushOut(zs, fd);
                break;
            }
            if(r != Z_OK && r != Z_BUF_ERROR)
            {
                gLastFailStage = kFailFinish;
                gLastFailCode = r;
                ok = false;
                break;
            }
            ok = FlushOut(zs, fd);
        }
        deflateEnd(&zs);
        sceIoClose(fd);
        // A partial file is worse than none: LoadColumnFile would reject and log it on every visit.
        if(!ok)
            sceIoRemove(job.path);
        return ok;
    }

    // Inflates from the open file into dst until it holds len bytes. gOut is the input buffer: the
    // worker runs one job at a time, so a load never shares it with a save.
    bool InflateInto(z_stream& zs, SceUID fd, unsigned char* dst, unsigned int len)
    {
        zs.next_out = dst;
        zs.avail_out = len;
        while(zs.avail_out > 0)
        {
            if(zs.avail_in == 0)
            {
                int n = sceIoRead(fd, gOut, kOutBytes);
                if(n <= 0)
                    return false;
                zs.next_in = gOut;
                zs.avail_in = (uInt)n;
            }
            int r = inflate(&zs, Z_NO_FLUSH);
            if(r == Z_STREAM_END)
                return zs.avail_out == 0;
            if(r != Z_OK && r != Z_BUF_ERROR)
                return false;
        }
        return true;
    }

    // Reads only what LoadColumnFile accepts without question: an LHC2/LHC3 file of this world and
    // column. Anything else (8-bit LHC1, a foreign or truncated file) fails here and the main thread
    // runs the synchronous loader, which already knows how to reject, delete and log those.
    bool ReadColumn(const LoadJob& job)
    {
        ChunkColumn* col = job.col;
        if(col == 0)
            return false;
        SceUID fd = sceIoOpen(job.path, PSP_O_RDONLY, 0);
        if(fd < 0)
            return false;
        gArenaUsed = 0;
        z_stream zs;
        memset(&zs, 0, sizeof(zs));
        zs.zalloc = ArenaAlloc;
        zs.zfree = ArenaFree;
        // 15 + 16: a gzip member with any window up to 32 KB (gzwrite's files use the full window).
        if(inflateInit2(&zs, 15 + 16) != Z_OK)
        {
            sceIoClose(fd);
            return false;
        }
        int header[7];
        bool ok = InflateInto(zs, fd, (unsigned char*)header, sizeof(header));
        if(ok)
            ok = (header[0] == 0x3243484C || header[0] == 0x3343484C) && header[1] == job.seed && header[2] == job.stamp &&
                 header[3] == col->cx && header[4] == col->cz && header[5] == col->chunkSize &&
                 header[6] == col->height;
        int genVersion = 1;    // LHC2 carries no version
        if(ok && header[0] == 0x3343484C)
            ok = InflateInto(zs, fd, (unsigned char*)&genVersion, sizeof(genVersion));
        if(ok)
            col->fileGenVersion = genVersion;
        for(int lz = 0; lz < col->chunkSize && ok; lz++)
        {
            for(int sy = 0; sy < col->sectionCount && ok; sy++)
            {
                int rows = col->height - (sy << 4);
                if(rows > 16) rows = 16;
                if(rows <= 0) break;
                ChunkSection* s = col->sections[sy];
                if(!s) { ok = false; break; }
                ok = InflateInto(zs, fd, (unsigned char*)(s->blocks + (lz << 8)), (unsigned int)(rows * 16) * sizeof(block_t));
            }
        }
        for(int lz = 0; lz < col->chunkSize && ok; lz++)
        {
            for(int sy = 0; sy < col->sectionCount && ok; sy++)
            {
                int rows = col->height - (sy << 4);
                if(rows > 16) rows = 16;
                if(rows <= 0) break;
                ChunkSection* s = col->sections[sy];
                if(!s) { ok = false; break; }
                ok = InflateInto(zs, fd, (unsigned char*)(s->settings + (lz << 8)), (unsigned int)(rows * 16) * sizeof(block_settings_t));
            }
        }
        inflateEnd(&zs);
        sceIoClose(fd);
        return ok;
    }

    int WorkerMain(SceSize, void*)
    {
        if(gCwd[0] != 0)
        {
            int chdirResult = sceIoChdir(gCwd);
            if(chdirResult < 0)
            {
                gLastFailStage = kFailChdir;
                gLastFailCode = chdirResult;
            }
        }
        for(;;)
        {
            sceKernelWaitSema(gWorkSema, 1, 0);
            if(gStop)
                break;
            // A load first: the streamer is waiting on it, while a save only holds memory.
            if(gLoad.state == kQueued)
            {
                gLoad.state = kWriting;
                const unsigned int t0 = sceKernelGetSystemTimeLow();
                gLoad.ok = ReadColumn(gLoad);
                gWorkerUs += sceKernelGetSystemTimeLow() - t0;
                gLoad.state = kDone;
                continue;
            }
            int pick = -1;
            for(int i = 0; i < kSlots; i++)
            {
                if(gJobs[i].state != kQueued)
                    continue;
                if(pick < 0 || (int)(gJobs[i].seq - gJobs[pick].seq) < 0)
                    pick = i;
            }
            if(pick < 0)
                continue;   // withdrawn by Reclaim after it was signalled
            Job& job = gJobs[pick];
            job.state = kWriting;
            const unsigned int t0 = sceKernelGetSystemTimeLow();
            job.ok = WriteColumn(job);
            gWorkerUs += sceKernelGetSystemTimeLow() - t0;
            if(job.ok)
                gSavesDone++;
            else
                gSavesFailed++;
            job.state = kDone;
        }
        return 0;
    }

    // Lets the lower-priority worker run. The main thread is the only one that can be here.
    void Yield()
    {
        sceKernelDelayThread(500);
    }
}

namespace ColumnSaver
{
    static char bootDir[kPathLen] = {};

    void SetBootPath(const char* path)
    {
        if(!path || !*path || gThread >= 0)
            return;
        const char* slash = strrchr(path, '/');
        const char* device = strchr(path, ':');
        if(!slash || !device || device == path || device >= slash || device[1] != '/' ||
           !slash[1] || slash - path >= kPathLen || strstr(path, "/../"))
            return;
        // Only accept an absolute, accessible executable path. Never change
        // the working directory or override the launcher's explicit handoff.
        SceIoStat st;
        if(sceIoGetstat(path, &st) < 0 || st.st_size <= 0)
            return;
        memcpy(bootDir, path, slash - path);
        bootDir[slash - path] = 0;
    }

    static const char* SaveDirectory()
    {
        const char* launch = MC_AppliedLaunchDir();
        return launch && strchr(launch, ':') ? launch : bootDir;
    }

    bool Start()
    {
        if(gThread >= 0)
            return true;
        for(int i = 0; i < kSlots; i++)
        {
            gJobs[i].state = kFree;
            gJobs[i].col = 0;
        }
        gLoad.state = kFree;
        gLoad.col = 0;
        gStop = false;
        gCwd[0] = 0;
        // sceIoChdir does not update newlib, so getcwd() is "/" on the console and a path built
        // from it (/Save/...) cannot be opened. The launch handoff is the real ms0: folder.
        {
            const char* launch = SaveDirectory();
            if(launch != 0 && strchr(launch, ':') != 0 && (int)strlen(launch) < kPathLen)
                strcpy(gCwd, launch);
        }
        Aurora::Utils::Logger::Instance()->LogMessage("column saver dir %s\n", gCwd[0] ? gCwd : "(none)");
        gWorkSema = sceKernelCreateSema("colsave_work", 0, 0, 64, 0);
        if(gWorkSema < 0)
            return false;
        gThread = sceKernelCreateThread("colsave", WorkerMain, kWorkerPriority, kWorkerStack, PSP_THREAD_ATTR_USER, 0);
        if(gThread < 0)
        {
            sceKernelDeleteSema(gWorkSema);
            gWorkSema = -1;
            return false;
        }
        if(sceKernelStartThread(gThread, 0, 0) < 0)
        {
            sceKernelDeleteThread(gThread);
            sceKernelDeleteSema(gWorkSema);
            gThread = gWorkSema = -1;
            return false;
        }
        return true;
    }

    void Stop()
    {
        if(gThread < 0)
            return;
        AbandonLoad();
        Drain();
        gStop = true;
        sceKernelSignalSema(gWorkSema, 1);
        sceKernelWaitThreadEnd(gThread, 0);
        sceKernelDeleteThread(gThread);
        sceKernelDeleteSema(gWorkSema);
        gThread = -1;
        gWorkSema = -1;
    }

    // The game's paths are relative to its own folder. The firmware keeps a current directory per
    // thread, and the worker has none until it chdirs. newlib's getcwd() is "/" here (sceIoChdir
    // never updates it), so the folder is the one the launch handoff applied.
    static bool AbsolutePath(const char* rel, char* out, int outLen)
    {
        if(strchr(rel, ':') != 0)
        {
            if((int)strlen(rel) >= outLen)
                return false;
            strcpy(out, rel);
            return true;
        }
        const char* cwd = gCwd;
        // Start() fills gCwd. A caller that builds a path first has to do it itself.
        if(cwd[0] == 0)
        {
            const char* launch = SaveDirectory();
            if(launch == 0 || strchr(launch, ':') == 0)
                return false;
            cwd = launch;
        }
        int n = (int)strlen(cwd);
        if(n + 1 + (int)strlen(rel) >= outLen)
            return false;
        sprintf(out, "%s/%s", cwd, rel);
        return true;
    }

    bool Enqueue(ChunkColumn* col, const char* path, int seed, int stamp)
    {
        if(col == 0 || path == 0)
            return false;
        char full[kPathLen];
        if(!AbsolutePath(path, full, kPathLen))
            return false;
        if(!Start())
            return false;
        for(int i = 0; i < kSlots; i++)
        {
            Job& job = gJobs[i];
            if(job.state != kFree)
                continue;
            job.col = col;
            strcpy(job.path, full);
            job.seed = seed;
            job.stamp = stamp;
            job.seq = gSeq++;
            job.ok = false;
            job.state = kQueued;
            sceKernelSignalSema(gWorkSema, 1);
            return true;
        }
        return false;
    }

    int Reap(ChunkColumn** out, int* outCx, int* outCz, int max)
    {
        int n = 0;
        for(int i = 0; i < kSlots && n < max; i++)
        {
            Job& job = gJobs[i];
            if(job.state != kDone)
                continue;
            out[n] = job.col;
            outCx[n] = job.col ? job.col->cx : 0;
            outCz[n] = job.col ? job.col->cz : 0;
            // A failed write leaves no file; report the column with no coordinates so the caller
            // does not mark one present.
            if(!job.ok)
            {
                outCx[n] = 0x7fffffff;
                outCz[n] = 0x7fffffff;
            }
            n++;
            job.col = 0;
            job.state = kFree;
        }
        return n;
    }

    ChunkColumn* Reclaim(int cx, int cz)
    {
        for(int i = 0; i < kSlots; i++)
        {
            Job& job = gJobs[i];
            if(job.state == kFree || job.col == 0)
                continue;
            if(job.col->cx != cx || job.col->cz != cz)
                continue;
            if(job.state == kQueued)
            {
                // Not started: withdraw it. The worker will wake, find nothing queued, and wait again.
                ChunkColumn* col = job.col;
                job.col = 0;
                job.state = kFree;
                return col;
            }
            while(job.state == kWriting)
                Yield();
            // kDone: the file is on the card and the column is still whole.
            ChunkColumn* col = job.col;
            job.col = 0;
            job.state = kFree;
            return col;
        }
        return 0;
    }

    bool Writing(int cx, int cz)
    {
        for(int i = 0; i < kSlots; i++)
        {
            const Job& job = gJobs[i];
            if(job.state == kWriting && job.col != 0 && job.col->cx == cx && job.col->cz == cz)
                return true;
        }
        return false;
    }

    bool EnqueueLoad(ChunkColumn* col, const char* path, int seed, int stamp)
    {
        if(col == 0 || path == 0 || gLoad.state != kFree)
            return false;
        char full[kPathLen];
        if(!AbsolutePath(path, full, kPathLen))
            return false;
        if(!Start())
            return false;
        // Pre-allocate sections on the main thread so the worker never calls malloc.
        col->EnsureAllSections();
        gLoad.col = col;
        strcpy(gLoad.path, full);
        gLoad.seed = seed;
        gLoad.stamp = stamp;
        gLoad.ok = false;
        gLoad.state = kQueued;
        sceKernelSignalSema(gWorkSema, 1);
        return true;
    }

    int PollLoad(ChunkColumn* col)
    {
        if(col == 0 || gLoad.col != col || gLoad.state == kFree)
            return kLoadUnknown;
        if(gLoad.state != kDone)
            return kLoadPending;
        const bool ok = gLoad.ok;
        gLoad.col = 0;
        gLoad.state = kFree;
        if(ok)
            col->CompactEmptySections();
        return ok ? kLoadOk : kLoadFailed;
    }

    void AbandonLoad()
    {
        if(gLoad.state == kFree)
            return;
        // Queued and not started: the worker will wake, find nothing, and wait again.
        if(gLoad.state == kQueued)
            gLoad.state = kDone;
        while(gLoad.state == kWriting)
            Yield();
        delete gLoad.col;
        gLoad.col = 0;
        gLoad.state = kFree;
    }

    bool HasFreeSlot()
    {
        for(int i = 0; i < kSlots; i++)
            if(gJobs[i].state == kFree)
                return true;
        return false;
    }

    bool Busy()
    {
        for(int i = 0; i < kSlots; i++)
            if(gJobs[i].state != kFree)
                return true;
        return false;
    }

    void Drain()
    {
        if(gThread < 0)
            return;
        for(;;)
        {
            bool pending = false;
            for(int i = 0; i < kSlots; i++)
                if(gJobs[i].state == kQueued || gJobs[i].state == kWriting)
                    pending = true;
            if(!pending)
                return;
            Yield();
        }
    }

    unsigned int SavesDone() { return gSavesDone; }
    unsigned int SavesFailed() { return gSavesFailed; }
    unsigned int WorkerUs() { return gWorkerUs; }

    void LastFailure(int& stage, int& code)
    {
        stage = gLastFailStage;
        code = gLastFailCode;
    }

    const char* LastFailPath() { return gLastFailPath; }
}
