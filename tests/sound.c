/* The sound the studio plays, on a machine of its own: the module links with the
 * core and nothing else, which is what building it here says. */
#include "studio/sound.h"
#include "core/core.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static tic_sfx Sfx;

// The sample channel 0 is playing, or -1: what playing and silencing differ in.
static s32 channelSample(tic_mem* tic)
{
    return ((tic_core*)tic)->state.sfx.channels[0].index;
}

static void testPlay(tic_mem* tic)
{
    enum
    {
        Id = 3
    };
    tic_sample* sample = &Sfx.samples.data[Id];

    sample->note = NoteStart;
    sample->octave = 4;

    sound_play(tic, &Sfx, Id);

    // The channel plays the sample it was handed.
    assert(channelSample(tic) == Id);

    puts("play ok");
}

static void testStop(tic_mem* tic)
{
    sound_stop(tic, 0);

    // Silenced: no sample left on the channel to play.
    assert(channelSample(tic) < 0);

    puts("stop ok");
}

static void setTrackRow(tic_track_row* row, s32 note, s32 octave, s32 sfx, tic_music_command command, s32 param)
{
    memset(row, 0, sizeof *row);
    row->note = (u8)(NoteStart + note);
    row->octave = octave;
    tic_tool_set_track_row_sfx(row, sfx);
    row->command = command;
    row->param1 = param >> 4;
    row->param2 = param & 0xf;
}

// A Dxy row delays its note by ticks, not by whole rows.
static void testMusicDelay(tic_mem* tic)
{
    tic_core* core = (tic_core*)tic;
    tic_track* track = &tic->ram->music.tracks.data[0];
    tic_track_pattern* pattern = &tic->ram->music.patterns.data[0];

    memset(track, 0, sizeof *track);
    memset(pattern, 0, sizeof *pattern);

    tic_tool_set_pattern_id(track, 0, 0, PATTERN_START);

    setTrackRow(&pattern->rows[0], 0, 4, 1, tic_music_cmd_empty, 0);
    setTrackRow(&pattern->rows[1], 2, 4, 2, tic_music_cmd_delay, 0x02);
    setTrackRow(&pattern->rows[2], 4, 4, 3, tic_music_cmd_delay, 0x04);
    setTrackRow(&pattern->rows[4], 5, 4, 4, tic_music_cmd_empty, 0);

    tic_api_music(tic, 0, 0, 0, true, false, -1, -1);

    s32 indexAt[25];

    for(s32 i = 0; i < 25; i++)
    {
        tic_core_sound_tick_start(tic);
        indexAt[i] = core->state.music.channels[0].index;
    }

    assert(indexAt[0] == 1);
    assert(indexAt[7] == 1);  // the delay has not reached its tick yet
    assert(indexAt[8] == 2);  // D-4 two ticks into its row
    assert(indexAt[16] == 3); // E-4 four ticks into its row
    assert(indexAt[24] == 4); // F-4 on its row

    puts("music delay ok");
}

// A delay that outlives its row is dropped even when the next frame leaves
// the channel empty: it must not fire on the new frame's row.
static void testMusicDelayWrap(tic_mem* tic)
{
    tic_core* core = (tic_core*)tic;
    tic_track* track = &tic->ram->music.tracks.data[0];
    tic_track_pattern* pattern = &tic->ram->music.patterns.data[0];

    memset(track, 0, sizeof *track);
    memset(pattern, 0, sizeof *pattern);

    // Two rows: the D08 sits on the last, and the next frame leaves the
    // channel empty while another channel keeps the frame alive.
    track->rows = MUSIC_PATTERN_ROWS - 2;
    tic_tool_set_pattern_id(track, 0, 0, PATTERN_START);
    tic_tool_set_pattern_id(track, 1, 1, PATTERN_START + 1);

    setTrackRow(&pattern->rows[0], 0, 4, 1, tic_music_cmd_empty, 0);
    setTrackRow(&pattern->rows[1], 2, 4, 2, tic_music_cmd_delay, 0x08);

    setTrackRow(&tic->ram->music.patterns.data[1].rows[0], 0, 4, 5, tic_music_cmd_empty, 0);

    tic_api_music(tic, 0, 0, 0, true, true, -1, -1);

    s32 indexAt[15];

    for(s32 i = 0; i < 15; i++)
    {
        tic_core_sound_tick_start(tic);
        indexAt[i] = core->state.music.channels[0].index;
    }

    assert(indexAt[0] == 1);
    assert(indexAt[12] == 1);
    assert(indexAt[14] == 1); // the D08 is not fired on the next frame

    puts("music delay wrap ok");
}

// A one-row pattern wraps without a row change: the frame boundary still ends
// the row, so its pending delay is dropped too.
static void testMusicDelayOneRowWrap(tic_mem* tic)
{
    tic_core* core = (tic_core*)tic;
    tic_track* track = &tic->ram->music.tracks.data[0];

    memset(track, 0, sizeof *track);
    memset(&tic->ram->music.patterns, 0, sizeof tic->ram->music.patterns);

    // One row per frame: the D08 is the whole frame, the next frame leaves
    // the channel empty while another channel keeps it alive.
    track->rows = MUSIC_PATTERN_ROWS - 1;
    tic_tool_set_pattern_id(track, 0, 0, PATTERN_START);
    tic_tool_set_pattern_id(track, 1, 1, PATTERN_START + 1);

    setTrackRow(&tic->ram->music.patterns.data[0].rows[0], 2, 4, 2, tic_music_cmd_delay, 0x08);
    setTrackRow(&tic->ram->music.patterns.data[1].rows[0], 0, 4, 5, tic_music_cmd_empty, 0);

    tic_api_music(tic, 0, 0, 0, true, true, -1, -1);

    s32 indexAt[10];

    for(s32 i = 0; i < 10; i++)
    {
        tic_core_sound_tick_start(tic);
        indexAt[i] = core->state.music.channels[0].index;
    }

    assert(indexAt[8] == -1); // the D08 does not fire on the next frame

    puts("music delay one-row wrap ok");
}

// A jump that lands on the same row index still drops the old frame's delay:
// it must not fire on the new frame.
static void testMusicDelayJump(tic_mem* tic)
{
    tic_core* core = (tic_core*)tic;
    tic_track* track = &tic->ram->music.tracks.data[0];

    memset(track, 0, sizeof *track);
    memset(&tic->ram->music.patterns, 0, sizeof tic->ram->music.patterns);

    // Frame 0 holds the D08 and a jump to frame 1 at the same row; frame 1
    // starts with its own note.
    tic_tool_set_pattern_id(track, 0, 0, PATTERN_START);
    tic_tool_set_pattern_id(track, 0, 1, PATTERN_START + 1);
    tic_tool_set_pattern_id(track, 1, 0, PATTERN_START + 2);

    setTrackRow(&tic->ram->music.patterns.data[0].rows[0], 2, 4, 2, tic_music_cmd_delay, 0x08);

    tic->ram->music.patterns.data[1].rows[0].command = tic_music_cmd_jump;
    tic->ram->music.patterns.data[1].rows[0].param1 = 1; // frame
    tic->ram->music.patterns.data[1].rows[0].param2 = 0; // beat: the same row

    setTrackRow(&tic->ram->music.patterns.data[2].rows[0], 0, 4, 3, tic_music_cmd_empty, 0);

    tic_api_music(tic, 0, 0, 0, true, false, -1, -1);

    s32 indexAt[10];

    for(s32 i = 0; i < 10; i++)
    {
        tic_core_sound_tick_start(tic);
        indexAt[i] = core->state.music.channels[0].index;
    }

    // The jump skips frame 1's row 0, but the old D08 must not sound there.
    assert(indexAt[8] == -1);

    puts("music delay jump ok");
}

// A track whose row `row` jumps to `beat` of frame 0.
static void setupJumpTrack(tic_mem* tic, s32 row, s32 beat)
{
    tic_track* track = &tic->ram->music.tracks.data[0];

    memset(track, 0, sizeof *track);
    memset(&tic->ram->music.patterns, 0, sizeof tic->ram->music.patterns);

    tic_tool_set_pattern_id(track, 0, 0, PATTERN_START);

    tic->ram->music.patterns.data[0].rows[row].command = tic_music_cmd_jump;
    tic->ram->music.patterns.data[0].rows[row].param1 = 0; // frame
    tic->ram->music.patterns.data[0].rows[row].param2 = (u8)beat;
}

// A backward jump with loop off ends the song: the export path asks for no
// loop, and a jump inside one frame must not repeat it forever.
static void testMusicJumpNoLoop(tic_mem* tic)
{
    setupJumpTrack(tic, 1, 0);

    tic_api_music(tic, 0, 0, 0, false, false, -1, -1);

    s32 ticks = 0;

    while(ticks < 30 && tic->ram->music_state.flag.music_status == tic_music_play)
    {
        tic_core_sound_tick_start(tic);
        ticks++;
    }

    assert(ticks < 30);
    assert(tic->ram->music_state.flag.music_status != tic_music_play);

    puts("music jump no loop ok");
}

// A forward jump is a skip, not a repeat: loop off keeps playing.
static void testMusicJumpForward(tic_mem* tic)
{
    setupJumpTrack(tic, 1, 2);

    tic_api_music(tic, 0, 0, 0, false, false, -1, -1);

    for(s32 i = 0; i < 30; i++)
        tic_core_sound_tick_start(tic);

    assert(tic->ram->music_state.flag.music_status == tic_music_play);
    assert(tic->ram->music_state.music.row >= 8);

    puts("music jump forward ok");
}

// A jump to the row it sits on is a timing reset, not a loop: it must not
// end a non-looping song.
static void testMusicJumpSameRow(tic_mem* tic)
{
    setupJumpTrack(tic, 4, 1); // row 4 to beat 1, which is row 4 again

    tic_api_music(tic, 0, 0, 0, false, false, -1, -1);

    for(s32 i = 0; i < 36; i++)
        tic_core_sound_tick_start(tic);

    assert(tic->ram->music_state.flag.music_status == tic_music_play);

    puts("music jump same row ok");
}

// A jump back to an earlier frame ends a non-looping song too.
static void testMusicJumpBackFrame(tic_mem* tic)
{
    tic_track* track = &tic->ram->music.tracks.data[0];

    memset(track, 0, sizeof *track);
    memset(&tic->ram->music.patterns, 0, sizeof tic->ram->music.patterns);

    tic_tool_set_pattern_id(track, 0, 0, PATTERN_START);
    tic_tool_set_pattern_id(track, 1, 0, PATTERN_START + 1);

    tic->ram->music.patterns.data[1].rows[0].command = tic_music_cmd_jump;
    tic->ram->music.patterns.data[1].rows[0].param1 = 0; // frame 0
    tic->ram->music.patterns.data[1].rows[0].param2 = 0; // beat 0

    tic_api_music(tic, 0, 1, 0, false, false, -1, -1);

    s32 ticks = 0;

    while(ticks < 30 && tic->ram->music_state.flag.music_status == tic_music_play)
    {
        tic_core_sound_tick_start(tic);
        ticks++;
    }

    assert(ticks < 30);
    assert(tic->ram->music_state.flag.music_status != tic_music_play);

    puts("music jump back frame ok");
}

// With loop on the same backward jump repeats the frame, as before.
static void testMusicJumpLoop(tic_mem* tic)
{
    setupJumpTrack(tic, 1, 0);

    tic_api_music(tic, 0, 0, 0, true, false, -1, -1);

    for(s32 i = 0; i < 30; i++)
        tic_core_sound_tick_start(tic);

    assert(tic->ram->music_state.flag.music_status == tic_music_play);

    puts("music jump loop ok");
}

int main(void)
{
    tic_mem* tic = tic_core_create(TIC80_SAMPLERATE, TIC80_PIXEL_COLOR_RGBA8888);
    assert(tic);

    testPlay(tic);
    testStop(tic);
    testMusicDelay(tic);
    testMusicDelayWrap(tic);
    testMusicDelayOneRowWrap(tic);
    testMusicDelayJump(tic);
    testMusicJumpNoLoop(tic);
    testMusicJumpForward(tic);
    testMusicJumpSameRow(tic);
    testMusicJumpBackFrame(tic);
    testMusicJumpLoop(tic);

    tic_core_close(tic);
    puts("sound ok");
    return 0;
}
