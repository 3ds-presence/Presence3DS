/*
 *   This file is part of Presence3DS
 *   Copyright (C) 2026 LeonLeBreton
 *
 *   This program is free software: you can redistribute it and/or modify
 *   it under the terms of the GNU General Public License as published by
 *   the Free Software Foundation, either version 3 of the License, or
 *   (at your option) any later version.
 *
 *   This program is distributed in the hope that it will be useful,
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *   GNU General Public License for more details.
 *
 *   You should have received a copy of the GNU General Public License
 *   along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 *   Additional Terms 7.b and 7.c of GPLv3 apply to this file:
 *       * Requiring preservation of specified reasonable legal notices or
 *         author attributions in that material or in the Appropriate Legal
 *         Notices displayed by works containing it.
 *       * Prohibiting misrepresentation of the origin of that material,
 *         or requiring that modified versions of such material be marked in
 *         reasonable ways as different from the original version.
 */

#include <3ds.h>
#include <stdio.h>
#include <string.h>
#include "discord/customRPC/read_memory.h"
#include "discord/customRPC/memory_config.h"
#include "discord/discord_log.h"
#include "discord/utils/printf.h"
#include "csvc.h"

#define DEST_ADDR 0x00100000
#define PAGE_SIZE 0x1000
#define PAGE_SLOTS 4
#define NO_PAGE   0xFFFFFFFF
#define MIN_ADDRESS 0x00100000 // nothing is mapped below the application code

static Handle g_mappedProcessHandle = 0;
static u32 g_mappedPid = 0;
static u32 g_slotPage[PAGE_SLOTS] = { NO_PAGE, NO_PAGE, NO_PAGE, NO_PAGE };
static u8 g_slotNext = 0;
static bool g_noHandleLogged = false; // 'no process handle' is logged once per open

void CustomRPC_Init(void)
{
    g_mappedProcessHandle = 0;
    g_mappedPid = 0;
    g_slotNext = 0;
    g_noHandleLogged = false;
    for(u32 i = 0; i < PAGE_SLOTS; i++)
        g_slotPage[i] = NO_PAGE;
}

static bool QueryState(u32 address, u32 *state)
{
    MemInfo memInfo;
    PageInfo pageInfo;

    if(R_FAILED(svcQueryMemory(&memInfo, &pageInfo, address)))
        return false;

    *state = memInfo.state;
    return true;
}

static bool MemoryFree(u32 address)
{
    u32 state;

    return QueryState(address, &state) && state == MEMSTATE_FREE;
}

static bool TargetRangeReadable(u32 address, u32 size)
{
    MemInfo memInfo;
    PageInfo pageInfo;
    u32 regionOffset;

    if(g_mappedProcessHandle == 0 || address < MIN_ADDRESS || address + size < address)
        return false;

    if(R_FAILED(svcQueryProcessMemory(&memInfo, &pageInfo, g_mappedProcessHandle, address)))
        return false;

    if(memInfo.state == MEMSTATE_FREE || memInfo.state == MEMSTATE_IO)
        return false;

    if(memInfo.base_addr > address)
        return false;

    regionOffset = address - memInfo.base_addr;
    return regionOffset <= memInfo.size && size <= memInfo.size - regionOffset;
}

// Free the slot
static bool SlotRelease(u32 idx)
{
    u32 dest = DEST_ADDR + idx * PAGE_SIZE;

    if(g_slotPage[idx] != NO_PAGE)
    {
        Result res;
        MemInfo memInfo;
        PageInfo pageInfo;
        u32 base, size, first, count;

        if(R_FAILED(svcQueryMemory(&memInfo, &pageInfo, dest)))
            return false;

        base = memInfo.base_addr;
        size = memInfo.size;
        first = (base - DEST_ADDR) / PAGE_SIZE;
        count = size / PAGE_SIZE;

        if(first >= PAGE_SLOTS || count > PAGE_SLOTS - first)
            return false;

        res = svcUnmapProcessMemoryEx(CUR_PROCESS_HANDLE, base, size);

        if(R_FAILED(res))
        {
            DiscordLog_Printf("[RPC] Unmap %08lX+%08lX failed: %08lX\n",
                              (unsigned long)base, (unsigned long)size, (unsigned long)res);
            return false; // keep the slots so the next access retries
        }

        for(u32 slot = first; slot < first + count; slot++)
            g_slotPage[slot] = NO_PAGE;

        return true;
    }

    if(MemoryFree(dest))
        return true;

    MemInfo memInfo;
    PageInfo pageInfo;
    if(R_SUCCEEDED(svcQueryMemory(&memInfo, &pageInfo, dest)))
        DiscordLog_Printf("[RPC] Slot %lu (%08lX) busy: state %d base %08lX size %08lX\n",
                          (unsigned long)idx, (unsigned long)dest, (int)memInfo.state,
                          (unsigned long)memInfo.base_addr, (unsigned long)memInfo.size);

    return false;
}

// Local pointer to 'address', mapping its page into a slot first if needed.
static void *MapAddress(u32 address)
{
    u32 page = address & ~(PAGE_SIZE - 1);
    u32 idx;

    if(g_mappedProcessHandle == 0)
    {
        if(!g_noHandleLogged)
        {
            DiscordLog_Printf("[RPC] Chain: no process handle\n");
            g_noHandleLogged = true;
        }

        return NULL;
    }

    for(idx = 0; idx < PAGE_SLOTS; idx++)
    {
        if(g_slotPage[idx] == page)
            return (void *)(DEST_ADDR + idx * PAGE_SIZE + (address & (PAGE_SIZE - 1)));
    }

    if(!TargetRangeReadable(page, PAGE_SIZE))
    {
        DiscordLog_Printf("[RPC] No mapped page at %08lX\n", (unsigned long)page);
        return NULL;
    }

    for(u32 attempt = 0; attempt < PAGE_SLOTS; attempt++)
    {
        u32 dest;
        Result res;

        idx = g_slotNext;
        g_slotNext = (idx + 1) % PAGE_SLOTS;
        dest = DEST_ADDR + idx * PAGE_SIZE;

        if(!SlotRelease(idx))
            continue;

        if(R_SUCCEEDED(res = svcMapProcessMemoryEx(CUR_PROCESS_HANDLE, dest, g_mappedProcessHandle,
                                                   page, PAGE_SIZE, 0)))
        {
            g_slotPage[idx] = page;
            return (void *)(dest + (address & (PAGE_SIZE - 1)));
        }

        DiscordLog_Printf("[RPC] Map %08lX -> %08lX failed: %08lX (pid %lu)\n",
                          (unsigned long)page, (unsigned long)dest, (unsigned long)res,
                          (unsigned long)g_mappedPid);
    }

    return NULL;
}

bool CustomRPC_MapPage(u32 pid)
{
    Result res;

    if(g_mappedProcessHandle != 0)
        CustomRPC_UnmapPage();

    if(R_FAILED(res = svcOpenProcess(&g_mappedProcessHandle, pid)))
    {
        g_mappedProcessHandle = 0;
        DiscordLog_Printf("[RPC] svcOpenProcess(%lu) failed: %08lX\n", (unsigned long)pid,
                          (unsigned long)res);
        return false;
    }

    g_mappedPid = pid;
    g_noHandleLogged = false;

    DiscordLog_Printf("[RPC] Opened pid %lu\n", (unsigned long)g_mappedPid);

    return true;
}

void CustomRPC_UnmapPage(void)
{
    for(u32 i = 0; i < PAGE_SLOTS; i++)
        if(g_slotPage[i] != NO_PAGE)
            SlotRelease(i);

    if(g_mappedProcessHandle != 0)
        svcCloseHandle(g_mappedProcessHandle);

    g_mappedProcessHandle = 0;
    g_mappedPid = 0;
}

// Copy 'size' bytes from the target, page by page.
static bool ReadRaw(u32 address, void *out, u32 size)
{
    u8 *dst = out;

    for(u32 done = 0; done < size; )
    {
        u32 chunk = PAGE_SIZE - ((address + done) & (PAGE_SIZE - 1));
        void *src = MapAddress(address + done);

        if(src == NULL)
            return false;

        if(chunk > size - done)
            chunk = size - done;

        memcpy(dst + done, src, chunk);
        done += chunk;
    }

    return true;
}

u8 CustomRPC_ReadByte(u32 address)
{
    u8 val = 0;
    ReadRaw(address, &val, sizeof(val));
    return val;
}

u16 CustomRPC_ReadHalfWord(u32 address)
{
    u16 val = 0;
    ReadRaw(address, &val, sizeof(val));
    return val;
}

u32 CustomRPC_ReadWord(u32 address)
{
    u32 val = 0;
    ReadRaw(address, &val, sizeof(val));
    return val;
}

// "read failed at 1503FC2C (step 2/3) 0FFFF21C=1503FAA4": the values already
// read tell a stale/garbage pointer apart from an object that isn't built yet.
static void LogChainFailure(const char *reason, u32 address, u8 step, u8 total,
                            const u32 *addrs, const u32 *vals, u8 count)
{
    char buf[160];
    int n = snprintf(buf, sizeof(buf), "[RPC] Chain: %s at %08lX (step %u/%u)",
                     reason, (unsigned long)address, step, total);

    for(u8 i = 0; i < count && n >= 0 && n < (int)sizeof(buf) - 1; i++)
        n += snprintf(buf + n, sizeof(buf) - n, " %08lX=%08lX",
                      (unsigned long)addrs[i], (unsigned long)vals[i]);

    DiscordLog_Printf("%s\n", buf);
}

u32 CustomRPC_ResolvePointerChain(u32 address, const u32 *offsets, u8 offset_count)
{
    u32 addrs[CUSTOMRPC_MAX_CHAIN + 1] = { 0 };
    u32 vals[CUSTOMRPC_MAX_CHAIN + 1] = { 0 };
    u8 steps = 0;
    u32 next;

    if(address == 0)
        return 0;

    if(offset_count == 0)
    {
        if(!TargetRangeReadable(address, 1))
        {
            DiscordLog_Printf("[RPC] Chain: %08lX not mapped\n", (unsigned long)address);
            return 0;
        }

        return address;
    }

    addrs[0] = address;
    if(!ReadRaw(address, &next, sizeof(next)) || next == 0)
    {
        LogChainFailure("read failed or null pointer", address, 1, offset_count,
                        addrs, vals, 0);
        return 0;
    }

    vals[steps++] = next;
    address = next;

    // Every offset but the last one moves to the next pointer. 
    // The last one is the offset of the value itself and must not be dereferenced
    for(u8 i = 0; i + 1 < offset_count; i++)
    {
        addrs[steps] = address + offsets[i];

        if(!ReadRaw(addrs[steps], &next, sizeof(next)) || next == 0)
        {
            LogChainFailure("read failed or null pointer", addrs[steps], i + 2, offset_count,
                            addrs, vals, steps);
            return 0;
        }

        vals[steps++] = next;
        address = next;
    }

    address += offsets[offset_count - 1];

    if(!TargetRangeReadable(address, 1))
    {
        LogChainFailure("value address not mapped", address, offset_count, offset_count,
                        addrs, vals, steps);
        return 0;
    }

    return address;
}

bool CustomRPC_ReadString(u32 address, char *out, u32 size)
{
    u32 len = size - 1;
    bool ok;

    if(size < 2 || address == 0)
        return false;

    ok = ReadRaw(address, out, len);

    // A string ending right before an unmapped page would fail as a block:
    // read it byte by byte instead.
    if(!ok)
    {
        for(len = 0; len < size - 1 && ReadRaw(address + len, out + len, 1) && out[len] != '\0'; len++);
    }

    out[len] = '\0';

    for(u32 i = 0; i < len && out[i] != '\0'; i++)
    {
        u8 c = (u8)out[i];

        // '&' would split the 'key=value&key=value' payload sent to the server.
        if(c < 0x20 || c > 0x7E || c == '&')
            out[i] = '?';
    }

    return ok || len > 0;
}

u32 CustomRPC_GetMappedPid(void)
{
    return g_mappedPid;
}
