// Moods (PLAN.md §3.6, Phase 8): the factory moods (core/engine/FactoryMoods.h) and the user's,
// XML files in ~/Music/UnzTable/Moods/<Name>.xml:
//
//   <UnzTableMood name="…" version="1.0.0">
//     <PARAM id="ratio" value="0.8"/>  …   a mood parameter's plain value (Parameters::moodValues)
//   </UnzTableMood>
//
// A parameter a file lacks takes its default, and ids it doesn't know are ignored, so files from
// later versions load (a 1.0 file has no Re-sync: it loads as Off). A mood is the 71 mood
// parameters only (Parameters::isMoodParameter):
// loading one leaves Play, Thru, Keys Input, Latch, Buffer Length, Liv-Mem and the buffer alone.
//
// The list: the factory moods (Init first), then the files by name. A user mood can't take a
// factory mood's name. Message thread only. Not host programs: the VST3 wrapper would add a
// program parameter to the host's list (frozen since Phase 4) and change it on the audio thread.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace unztable
{
    class UnzTableProcessor;

    class MoodLibrary
    {
    public:
        struct Entry
        {
            juce::String name, about;
            int factory = -1;             // index into factoryMoods(), or -1 for a file
            juce::File file;
        };

        explicit MoodLibrary (UnzTableProcessor& p) : processor (p) {}

        static constexpr const char* fileTag = "UnzTableMood";
        static juce::String fileExtension() { return ".xml"; }
        // ~/Music/UnzTable/Moods (the tests point it elsewhere).
        static juce::File userFolder();
        static void setUserFolderForTests (const juce::File& folder);

        // Lists the factory moods and the files on disk again.
        void rescan();
        const juce::Array<Entry>& getEntries();

        // The entry named as the mood loaded last (a factory mood before a file), or -1.
        int current();

        bool load (int index);
        bool step (int delta);            // the previous or next mood, wrapping

        // Saves the mood parameters now as <Name>.xml (over a file of that name) and makes it
        // the loaded mood. Fails on an empty name or a factory mood's name.
        juce::Result save (const juce::String& name);
        bool isFactoryName (const juce::String& name) const;
        bool fileExists (const juce::String& name) const;

        // A mood file's tree, or an invalid tree.
        static juce::ValueTree readFile (const juce::File& file);
        // Factory mood `index`'s tree: its values for the mood parameters.
        static juce::ValueTree factoryTree (int index);

    private:
        static juce::String cleanName (const juce::String& name);
        UnzTableProcessor& processor;
        juce::Array<Entry> entries;
        bool scanned = false;
    };
}
