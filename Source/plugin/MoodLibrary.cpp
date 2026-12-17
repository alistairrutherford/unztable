#include "MoodLibrary.h"
#include "UnzTableProcessor.h"
#include "../core/engine/FactoryMoods.h"

namespace unztable
{
    namespace
    {
        juce::File& testFolder()
        {
            static juce::File folder;
            return folder;
        }
    }

    juce::File MoodLibrary::userFolder()
    {
        if (testFolder() != juce::File())
            return testFolder();
        return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("UnzTable").getChildFile ("Moods");
    }

    void MoodLibrary::setUserFolderForTests (const juce::File& folder) { testFolder() = folder; }

    juce::String MoodLibrary::cleanName (const juce::String& name)
    {
        return juce::File::createLegalFileName (name.trim()).trim();
    }

    void MoodLibrary::rescan()
    {
        entries.clear();
        const auto& factory = factoryMoods();
        for (int i = 0; i < (int) factory.size(); ++i)
            entries.add ({ factory[(size_t) i].name, factory[(size_t) i].about, i, {} });

        juce::Array<Entry> files;
        for (const auto& f : userFolder().findChildFiles (juce::File::findFiles, false, "*" + fileExtension()))
            if (! isFactoryName (f.getFileNameWithoutExtension()))
                files.add ({ f.getFileNameWithoutExtension(), {}, -1, f });
        std::sort (files.begin(), files.end(), [] (const Entry& a, const Entry& b) { return a.name.compareNatural (b.name) < 0; });
        entries.addArray (files);
        scanned = true;
    }

    const juce::Array<MoodLibrary::Entry>& MoodLibrary::getEntries()
    {
        if (! scanned)
            rescan();
        return entries;
    }

    int MoodLibrary::current()
    {
        const auto& all = getEntries();
        const auto name = processor.getMoodName();
        for (int i = 0; i < all.size(); ++i)
            if (all[i].name == name)
                return i;
        return -1;
    }

    bool MoodLibrary::load (int index)
    {
        const auto& all = getEntries();
        if (index < 0 || index >= all.size())
            return false;
        const auto e = all[index];
        const auto tree = e.factory >= 0 ? factoryTree (e.factory) : readFile (e.file);
        if (! tree.isValid())
            return false;
        processor.applyMood (tree, e.name);
        return true;
    }

    bool MoodLibrary::step (int delta)
    {
        const int n = getEntries().size();
        if (n == 0)
            return false;
        const int at = current();
        const int next = at < 0 ? (delta > 0 ? 0 : n - 1) : ((at + delta) % n + n) % n;
        return load (next);
    }

    bool MoodLibrary::isFactoryName (const juce::String& name) const
    {
        for (const auto& f : factoryMoods())
            if (juce::String (f.name).equalsIgnoreCase (name.trim()))
                return true;
        return false;
    }

    bool MoodLibrary::fileExists (const juce::String& name) const
    {
        const auto clean = cleanName (name);
        return clean.isNotEmpty() && userFolder().getChildFile (clean + fileExtension()).existsAsFile();
    }

    juce::Result MoodLibrary::save (const juce::String& name)
    {
        const auto clean = cleanName (name);
        if (clean.isEmpty())
            return juce::Result::fail ("A mood needs a name.");
        if (isFactoryName (clean))
            return juce::Result::fail ("\"" + clean + "\" is a factory mood's name: choose another.");

        const auto folder = userFolder();
        if (const auto made = folder.createDirectory(); made.failed())
            return made;
        auto tree = processor.currentMoodTree();
        tree.setProperty ("name", clean, nullptr);
        const auto file = folder.getChildFile (clean + fileExtension());
        const auto xml = tree.createXml();
        if (xml == nullptr || ! xml->writeTo (file))
            return juce::Result::fail ("Couldn't write " + file.getFullPathName());

        processor.applyMood (tree, clean);   // the same values: it marks them as the loaded mood
        rescan();
        return juce::Result::ok();
    }

    juce::ValueTree MoodLibrary::readFile (const juce::File& file)
    {
        // JUCE's parser takes a file cut short ("<UnzTableMood" alone) without an error, so a
        // file must also end as a whole document does.
        const auto text = file.loadFileAsString().trimEnd();
        if (! text.endsWith ("</" + juce::String (fileTag) + ">") && ! text.endsWith ("/>"))
            return {};
        juce::XmlDocument doc (text);
        if (auto xml = doc.getDocumentElement(); xml != nullptr && doc.getLastParseError().isEmpty())
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            if (tree.hasType (fileTag))
                return tree;
        }
        return {};
    }

    juce::ValueTree MoodLibrary::factoryTree (int index)
    {
        juce::ValueTree tree (fileTag);
        const auto& all = factoryMoods();
        if (index < 0 || index >= (int) all.size())
            return tree;
        tree.setProperty ("name", juce::String (all[(size_t) index].name), nullptr);
        for (const auto& [id, value] : Parameters::moodValues (all[(size_t) index].mood))
            tree.appendChild (juce::ValueTree ("PARAM", { { "id", id }, { "value", value } }), nullptr);
        return tree;
    }
}
