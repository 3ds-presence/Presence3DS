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

#pragma once

#include <3ds/types.h>

void CustomRPC_Init(void);
bool CustomRPC_MapPage(u32 pid);
void CustomRPC_UnmapPage(void);
u32 CustomRPC_GetMappedPid(void);

u8 CustomRPC_ReadByte(u32 address);
u16 CustomRPC_ReadHalfWord(u32 address);
u32 CustomRPC_ReadWord(u32 address);
bool CustomRPC_ReadString(u32 address, char *out, u32 size);

// Follow a pointer chain
// Returns the final address, or 0 on a failed read or a null pointer.
u32 CustomRPC_ResolvePointerChain(u32 address, const u32 *offsets, u8 offset_count);

