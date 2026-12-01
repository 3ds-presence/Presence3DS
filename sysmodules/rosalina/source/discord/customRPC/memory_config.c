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

#include <string.h>
#include <stdlib.h>
#include <3ds.h>
#include "discord/utils/printf.h"
#include "discord/customRPC/memory_config.h"
#include "discord/customRPC/read_memory.h"
#include "discord/discord_log.h"

typedef struct
{
    u32 address;
    u32 offsets[CUSTOMRPC_MAX_CHAIN]; // '+off' pointer dereferences
    u8 offset_count;                  // 0 = direct read at address
    char type; // 'b', 'h', 'w' or 's'
} AddressEntry;

static AddressEntry g_entries[CUSTOMRPC_MAX_ENTRIES];
static int g_entry_count;
static u64 g_loaded_titleid; // 0 = no config loaded for current title
static bool g_tried;         // true if we already attempted to load for this titleId

// Parse one entry: "AAAAAAAAx" (direct read) or "AAAAAAAA+188+18A0+8s".
static bool parse_entry(const char *token, AddressEntry *entry)
{
    char *p;
    u32 address = (u32)strtoul(token, &p, 16); // must be exactly 8 hex digits

    if(p != token + 8 || address == 0)
        return false;

    entry->address = address;
    entry->offset_count = 0;

    while(*p == '+')
    {
        char *next;
        u32 offset;

        if(entry->offset_count >= CUSTOMRPC_MAX_CHAIN)
            return false;

        offset = (u32)strtoul(p + 1, &next, 16);
        if(next == p + 1) // '+' without any hex digit
            return false;

        entry->offsets[entry->offset_count++] = offset;
        p = next;
    }

    if(*p == '\0') // a chain without a type letter reads a word
    {
        entry->type = 'w';
        return entry->offset_count > 0;
    }

    if(p[1] != '\0')
        return false;

    entry->type = *p;
    if(entry->offset_count > 0)
        return entry->type == 'b' || entry->type == 'h' || entry->type == 'w' || entry->type == 's';

    return entry->type == 'b' || entry->type == 'h' || entry->type == 'w';
}

// Parse entries separated by ',' or whitespace into g_entries. buf is modified
// in place.
static void parse_entries(char *buf)
{
    char *saveptr = NULL;
    for(char *token = strtok_r(buf, ",\t\r\n ", &saveptr);
        token && g_entry_count < CUSTOMRPC_MAX_ENTRIES;
        token = strtok_r(NULL, ",\t\r\n ", &saveptr))
    {
        if(!parse_entry(token, &g_entries[g_entry_count]))
        {
            DiscordLog_Printf("[RPC] Invalid entry: %s\n", token);
            continue;
        }

        g_entry_count++;
    }
}

bool CustomRPC_LoadConfigFromString(u64 titleId, const char *data)
{
    char buf[CUSTOMRPC_EXTRA_SIZE];

    CustomRPC_ClearConfig();

    if(data == NULL)
        return false;

    strncpy(buf, data, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    DiscordLog_Printf("[RPC] Server code (%u bytes): %s\n", (u32)strlen(buf), buf);
    parse_entries(buf);

    g_loaded_titleid = titleId;
    g_tried = true;

    if(g_entry_count > 0)
    {
        DiscordLog_Printf("[RPC] Loaded %d server address(es) for %016llX\n",
                          g_entry_count, titleId);
        return true;
    }

    DiscordLog_Printf("[RPC] No valid entries in server code for %016llX\n", titleId);
    return false;
}

bool CustomRPC_HasConfig(void)
{
    return g_tried && g_entry_count > 0 && g_loaded_titleid != 0;
}

bool CustomRPC_TriedForTitle(u64 titleId)
{
    return g_tried && g_loaded_titleid == titleId;
}

void CustomRPC_MarkTried(u64 titleId)
{
    g_tried = true;
    g_loaded_titleid = titleId;
}

void CustomRPC_BuildExtraString(char *extra_out, size_t extra_size)
{
    extra_out[0] = '\0';

    if (!CustomRPC_HasConfig())
    {
        DiscordLog_Printf("[RPC] No config loaded, extra empty\n");
        return;
    }

    int pos = 0;
    for (int i = 0; i < g_entry_count && pos < (int)extra_size; i++)
    {
        const AddressEntry *entry = &g_entries[i];

        char spec[9 + CUSTOMRPC_MAX_CHAIN * 11 + 2];
        int spec_len = snprintf(spec, sizeof(spec), "%08lX", (unsigned long)entry->address);
        for (u8 k = 0; k < entry->offset_count; k++)
            spec_len += snprintf(spec + spec_len, sizeof(spec) - (size_t)spec_len,
                                 "+%lX", (unsigned long)entry->offsets[k]);
        if (entry->offset_count > 0)
            snprintf(spec + spec_len, sizeof(spec) - (size_t)spec_len, "%c", entry->type);

        u32 addr = CustomRPC_ResolvePointerChain(entry->address, entry->offsets,
                                                 entry->offset_count);
        if (addr == 0) // null pointer in the chain: drop the entry
            continue;

        DiscordLog_Printf("[RPC] %s -> %08lX\n", spec, (unsigned long)addr);

        u64 val = 0;
        const char *fmt;
        char str[CUSTOMRPC_STRING_SIZE];

        switch (entry->type)
        {
        case 'b':
            val = CustomRPC_ReadByte(addr);
            fmt = "%s=%02lX";
            break;
        case 'h':
            val = CustomRPC_ReadHalfWord(addr);
            fmt = "%s=%04lX";
            break;
        case 's':
            CustomRPC_ReadString(addr, str, sizeof(str));
            fmt = "%s=%s";
            break;
        default: // 'w'
            val = CustomRPC_ReadWord(addr);
            fmt = "%s=%08lX";
            break;
        }

        // Built aside: the total buffer is fixed (RAM is tight), so an entry
        // that doesn't fit is dropped whole instead of truncated.
        char item[CUSTOMRPC_STRING_SIZE + sizeof(spec)];
        int needed = entry->type == 's'
                   ? snprintf(item, sizeof(item), fmt, spec, str)
                   : snprintf(item, sizeof(item), fmt, spec, (unsigned long)val);
        int sep = pos > 0 ? 1 : 0;

        if (needed < 0 || pos + sep + needed >= (int)extra_size)
        {
            DiscordLog_Printf("[RPC] Extra full, dropped from entry %d (%s)\n", i, spec);
            break;
        }

        if (sep)
            extra_out[pos++] = '&';
        memcpy(extra_out + pos, item, (size_t)needed + 1);
        pos += needed;
    }

    DiscordLog_Printf("[RPC] Extra string (%d bytes): %s\n", (int)strlen(extra_out), extra_out);
}

void CustomRPC_ClearConfig(void)
{
    g_entry_count = 0;
    g_loaded_titleid = 0;
    g_tried = false;
}
