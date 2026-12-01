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
#include <3ds/services/fs.h>

// One activity loop iteration: query the current title, fetch its server-side
// script if needed, and build the activity string.
// Returns 0 on success, non-zero when the script fetch failed
int discord_activity_tick(char *buffer, size_t buffer_size);

// Builds the activity string from the given title (SMDH name/publisher) and
// the CustomRPC memory values.
void create_activity_string(char* buffer, size_t buffer_size,
                            u64 tid, FS_MediaType mediaType, u32 pid);

void discord_activity_note_running_title(u64 tid);
void discord_activity_reset_play_time_cache(void);
