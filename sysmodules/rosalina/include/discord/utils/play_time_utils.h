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
 *   along with this program.  If not, see <https://www.gnu.org/licenses/>.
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

/// State of the PTM play history ring buffer.
typedef enum PlayHistoryRingState
{
    PLAY_HISTORY_COMPLETE = 0,  ///< No event was ever overwritten, totals are exact.
    PLAY_HISTORY_SATURATED = 1, ///< Oldest events are lost, totals are lower bounds.
    PLAY_HISTORY_UNKNOWN = 2,   ///< PTM unreachable or unreadable.
} PlayHistoryRingState;

/// Get the state of the PTM play history ring buffer.
PlayHistoryRingState get_play_history_ring_state(void);

/// Total recorded play time of one title, in minutes
u32 get_play_time_minutes(u64 tid);

