// Phase 0 core test: the MIDI file writer and reader copied from ChordChimp still round-trip
// under UnzTable's namespace (Export, PLAN.md §3.5, builds on them in Phase 6). Plain C++.
#include "TestUtil.h"
#include "core/midiio/MidiFile.h"
#include "core/engine/Transport.h"
#include <cmath>

using namespace unztable;
using testutil::check;

int main()
{
    std::cout << "== MIDI file round trip ==\n";
    {
        MidiSong song;
        song.ppq = 960;
        song.bpm = 124.0;
        song.name = "UnzTable test";
        song.notes = { { 0, 240, 60, 100, 0 }, { 0, 480, 67, 90, 0 }, { 960, 1200, 63, 70, 0 }, { 3600, 3840, 72, 127, 0 } };

        const auto bytes = writeMidiFile (song);
        check (bytes.size() > 14 && bytes[0] == 'M' && bytes[1] == 'T' && bytes[2] == 'h' && bytes[3] == 'd',
               "the file starts with an MThd header");

        MidiSong back;
        std::string error;
        const bool ok = readMidiFile (bytes.data(), bytes.size(), back, error);
        check (ok, "it reads back" + (error.empty() ? std::string() : " (" + error + ")"));
        check (back.ppq == 960 && std::abs (back.bpm - 124.0) < 0.01 && back.numerator == 4 && back.denominator == 4,
               "ppq, tempo and time signature survive");
        bool same = back.notes.size() == song.notes.size();
        for (size_t i = 0; same && i < song.notes.size(); ++i)
        {
            const auto& a = song.notes[i];
            const auto& b = back.notes[i];
            same = a.start == b.start && a.end == b.end && a.pitch == b.pitch && a.velocity == b.velocity;
        }
        check (same, "every note survives (start, end, pitch, velocity)");

        std::string err2;
        MidiSong junk;
        const uint8_t garbage[] = { 'n', 'o', 't', ' ', 'm', 'i', 'd', 'i' };
        check (! readMidiFile (garbage, sizeof (garbage), junk, err2) && ! err2.empty(), "garbage is refused with an error");
    }

    std::cout << "== Transport ==\n";
    {
        Transport t;
        t.sampleRate = 48000.0;
        t.bpm = 120.0;
        check (std::abs (t.samplesPerBeat() - 24000.0) < 1e-9, "120 bpm at 48 kHz is 24,000 samples a beat");
        t.numerator = 7;
        t.denominator = 8;
        check (std::abs (t.barLength() - 3.5) < 1e-9, "a 7/8 bar is 3.5 quarter notes");
    }

    return testutil::finish ("test_midifile");
}
