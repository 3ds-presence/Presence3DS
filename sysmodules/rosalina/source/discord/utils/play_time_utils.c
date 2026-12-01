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


#include <3ds.h>
#include "discord/utils/play_time_utils.h"

// Events fetched per IPC call (12 bytes each)
#define PLAY_HISTORY_CHUNK 64 // 64 * 12 = 768 bytes

static bool g_ptm_ready = false;

static bool play_history_ready(void)
{
    if(!g_ptm_ready && R_SUCCEEDED(ptmPlaysInit()))
        g_ptm_ready = true;

    return g_ptm_ready;
}

// State of one walk of the ring, replaying the Activity Log's bookkeeping.
typedef struct PlayScanState
{
    u64 title;              // title being measured
    u64 foreground;         // title currently in the foreground, 0 for none
    u32 totalMinutes;       // play time accumulated so far
    s32 segmentStart;       // minute the open segment began, -1 when not charging
    s32 oldClockMinutes;    // minute of the pending clock change, -1 when none
} PlayScanState;

// Books one stretch of foreground time, at least one minute.
static void book_segment(PlayScanState *state, s32 start, s32 end)
{
    if(start < 0)
        return;

    state->totalMinutes += (end > start) ? (u32)(end - start) : 1u;
}

// Takes the foreground away: applet, launch, exit or power off.
static void close_foreground(PlayScanState *state, s32 minutes)
{
    if(state->foreground == state->title)
        book_segment(state, state->segmentStart, minutes);

    state->foreground = 0;
    state->segmentStart = -1;
}

// Puts title in the foreground at minutes, charging from that minute on.
static void start_foreground(PlayScanState *state, u64 title, s32 minutes)
{
    state->foreground = title;
    state->segmentStart = minutes;
}

// Shell closed (lid, power button): charging stops until the next open, with
// the foreground title left in place (segmentStart < 0 while it is suspended).
static void shell_closed(PlayScanState *state, s32 minutes)
{
    if(state->foreground == state->title && state->segmentStart >= 0)
    {
        book_segment(state, state->segmentStart, minutes);
        state->segmentStart = -1;
    }
}

static void shell_opened(PlayScanState *state, s32 minutes)
{
    if(state->foreground != 0 && state->segmentStart < 0)
        state->segmentStart = minutes;
}

// Shifts the open segment so a clock change is not counted as play time.
static void clock_changed(PlayScanState *state, s32 newMinutes)
{
    if(state->segmentStart >= 0)
        state->segmentStart += newMinutes - state->oldClockMinutes;
}

// One event of the log, applied to the scan state.
static void apply_event(PlayScanState *state, const PtmPlayEvent *event)
{
    s32 minutes = (s32)event->minutesSince2000;
    u64 eventTitle = ptmGetPlayEventTitleId(*event);

    switch(event->type)
    {
        case PTMPLAYEVENT_APPLICATION_LAUNCH:
        case PTMPLAYEVENT_JUMP_TO_APPLICATION:
        case PTMPLAYEVENT_APPLET_LAUNCH:
        case PTMPLAYEVENT_JUMP_TO_APPLET:
            // A title or an applet (HOME Menu, notes, camera...) takes the
            // foreground away from whatever was charged.
            close_foreground(state, minutes);
            start_foreground(state, eventTitle, minutes);
            break;

        case PTMPLAYEVENT_APPLICATION_EXIT:
        case PTMPLAYEVENT_LEAVE_APPLICATION:
            if(eventTitle == state->foreground)
                close_foreground(state, minutes);
            break;

        case PTMPLAYEVENT_APPLET_EXIT:
        case PTMPLAYEVENT_LEAVE_APPLET:
        case PTMPLAYEVENT_SYSTEM_SHUTDOWN:
            // Nothing is in the foreground until something jumps back.
            close_foreground(state, minutes);
            break;

        case PTMPLAYEVENT_SHELL_CLOSE:
            shell_closed(state, minutes);
            break;

        case PTMPLAYEVENT_SHELL_OPEN:
            shell_opened(state, minutes);
            break;

        case PTMPLAYEVENT_USER_TIME_CHANGE_OLD_TIME:
            state->oldClockMinutes = minutes;
            break;

        case PTMPLAYEVENT_USER_TIME_CHANGE_NEW_TIME:
            if(state->oldClockMinutes >= 0)
            {
                clock_changed(state, minutes);
                state->oldClockMinutes = -1;
            }
            break;

        default:
            break;
    }
}

// Walks the ring in order, chunk by chunk, and returns the play time of tid in
// minutes.
static u32 scan_play_history(u64 tid, s32 start, s32 count)
{
    PlayScanState state = {
        .title = tid,
        .segmentStart = -1,
        .oldClockMinutes = -1,
    };
    PtmPlayEvent events[PLAY_HISTORY_CHUNK];
    s32 read;

    for(read = 0; read < count; )
    {
        s32 index = (start + read) % (s32)PTM_MAX_PLAY_EVENTS;
        s32 chunk = count - read;
        s32 endIndex = 0;
        s32 i;

        if(chunk > PLAY_HISTORY_CHUNK)
            chunk = PLAY_HISTORY_CHUNK;

        // Never let one read cross the end of the ring buffer array
        if(index + chunk > (s32)PTM_MAX_PLAY_EVENTS)
            chunk = (s32)PTM_MAX_PLAY_EVENTS - index;

        if(R_FAILED(PTMPLAYS_GetPlayHistory(&endIndex, events, index, chunk)))
            return 0;

        for(i = 0; i < chunk; i++)
            apply_event(&state, &events[i]);

        read += chunk;
    }

    return state.totalMinutes;
}

// Reads the ring bounds, or returns false when PTM cannot answer.
static bool play_history_bounds(s32 *start, s32 *count)
{
    if(R_FAILED(PTMPLAYS_GetPlayHistoryStart(start)))
        return false;
    if(R_FAILED(PTMPLAYS_GetPlayHistorySize(count)))
        return false;

    if(*count <= 0)
        return false;
    if(*count > (s32)PTM_MAX_PLAY_EVENTS)
        *count = (s32)PTM_MAX_PLAY_EVENTS;

    *start %= (s32)PTM_MAX_PLAY_EVENTS;

    return true;
}

u32 get_play_time_minutes(u64 tid)
{
    s32 start, count;

    if(!play_history_ready() || !play_history_bounds(&start, &count))
        return 0;

    return scan_play_history(tid, start, count);
}

PlayHistoryRingState get_play_history_ring_state(void)
{
    s32 count;

    if(!play_history_ready())
        return PLAY_HISTORY_UNKNOWN;

    if(R_FAILED(PTMPLAYS_GetPlayHistorySize(&count)))
        return PLAY_HISTORY_UNKNOWN;

    if(count < 0)
        return PLAY_HISTORY_UNKNOWN;

    return (count >= (s32)PTM_MAX_PLAY_EVENTS) ? PLAY_HISTORY_SATURATED : PLAY_HISTORY_COMPLETE;
}
