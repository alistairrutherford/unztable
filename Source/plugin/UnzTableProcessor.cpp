#include "UnzTableProcessor.h"
#include "../core/engine/FactoryMoods.h"
#include "../ui/UnzTableEditor.h"

namespace unztable
{
    juce::AudioProcessor::BusesProperties UnzTableProcessor::makeBuses()
    {
        // An instrument with a silent stereo output: hosts route MIDI-only instruments more
        // reliably when there's an audio bus (as ChordChimp).
        return BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true);
    }

    UnzTableProcessor::UnzTableProcessor()
        : AudioProcessor (makeBuses()),
          parameters (*this, nullptr, "PARAMETERS", Parameters::createLayout()),
          reader (parameters),
          engine (std::make_unique<StreamEngine>()),
          moods (std::make_unique<MoodLibrary> (*this))
    {
        output.ensureSize (midiCapacity);
        setLoadedMood (MoodLibrary::factoryTree (0), "Init");
        clockAllowed.store (wrapperType == wrapperType_Standalone, std::memory_order_relaxed);
    }

    void UnzTableProcessor::prepareToPlay (double, int)
    {
        output.ensureSize (midiCapacity);
        engine->requestReset();   // a new sample rate or a restart: end every note, start over
        clockPpq = 0.0;
    }

    bool UnzTableProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
    {
        const auto out = layouts.getMainOutputChannelSet();
        return layouts.getMainInputChannelSet().isDisabled()
            && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
    }

    void UnzTableProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        run (buffer, midi, false);
    }

    void UnzTableProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        run (buffer, midi, true);
    }

    Transport UnzTableProcessor::readTransport (bool& hasPosition) const
    {
        Transport t;
        t.sampleRate = getSampleRate() > 0.0 ? getSampleRate() : 44100.0;
        hasPosition = false;
        auto* ph = getPlayHead();
        if (ph == nullptr)
            return t;
        const auto pos = ph->getPosition();
        if (! pos.hasValue())
            return t;
        // A transport has a musical position. JUCE's Standalone player gives a position with only
        // the time in samples (no ppq, no tempo, never playing): that is no transport.
        const auto ppq = pos->getPpqPosition();
        hasPosition = ppq.hasValue();
        t.playing = pos->getIsPlaying() && ppq.hasValue();
        t.ppq = ppq.orFallback (0.0);
        if (const auto bpm = pos->getBpm(); bpm.hasValue() && *bpm > 0.0)
            t.bpm = *bpm;
        if (const auto sig = pos->getTimeSignature(); sig.hasValue() && sig->numerator > 0 && sig->denominator > 0)
        {
            t.numerator = sig->numerator;
            t.denominator = sig->denominator;
        }
        t.looping = pos->getIsLooping();
        if (const auto loop = pos->getLoopPoints(); loop.hasValue())
        {
            t.loopStart = loop->ppqStart;
            t.loopEnd = loop->ppqEnd;
        }
        if (const auto bar = pos->getPpqPositionOfLastBarStart(); bar.hasValue())
        {
            t.hasBarStart = true;
            t.barStartPpq = *bar;
        }
        return t;
    }

    void UnzTableProcessor::run (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, bool bypassed)
    {
        juce::ScopedNoDenormals noDenormals;
        buffer.clear();
        const int numSamples = buffer.getNumSamples();

        // The parameters, then Keys Input.
        reader.readInto (mood);
        keys.setLatch (reader.latch());
        uint32_t received = 0;
        for (const auto meta : midi)
        {
            ++received;
            const auto m = meta.getMessage();
            if (m.isNoteOn())
                keys.noteOn (m.getNoteNumber());
            else if (m.isNoteOff())
                keys.noteOff (m.getNoteNumber());
            else if (m.isAllNotesOff() || m.isAllSoundOff())
                keys.releaseAll();
        }
        if (received > 0)
            eventsIn.fetch_add (received, std::memory_order_relaxed);
        if (reader.keysInput())
            keys.applyTo (mood);

        // The stream: stopped when the transport is, when Play is off and when bypassed. With no
        // transport in the Standalone, the internal clock: running while Play is on, from bar 1.
        bool hasPosition = false;
        Transport t = readTransport (hasPosition);
        const bool internal = ! hasPosition && clockAllowed.load (std::memory_order_relaxed);
        internalClockRunning.store (internal, std::memory_order_relaxed);
        if (internal)
        {
            t.bpm = getClockBpm();
            t.numerator = t.denominator = 4;
            t.playing = ! bypassed && reader.play();
            if (! t.playing)
                clockPpq = 0.0;
            t.ppq = clockPpq;
            t.hasBarStart = true;
            t.barStartPpq = std::floor (clockPpq / 4.0) * 4.0;
        }
        transportPlaying.store (t.playing, std::memory_order_relaxed);
        hostBpm.store (t.bpm, std::memory_order_relaxed);
        hostNumerator.store (t.numerator, std::memory_order_relaxed);
        hostDenominator.store (t.denominator, std::memory_order_relaxed);
        if (bypassed || ! reader.play())
            t.playing = false;
        engine->process (t, numSamples, mood, events);
        if (internal && t.playing)
            clockPpq += numSamples / t.samplesPerBeat();
        streamPlaying.store (t.playing, std::memory_order_relaxed);
        if (t.playing)
        {
            beatNow.store (t.ppq + numSamples / t.samplesPerBeat(), std::memory_order_relaxed);
            barBeats.store (t.barLength(), std::memory_order_relaxed);
        }
        const int poolSize = reader.keysInput() ? keys.poolSize() : 0;
        for (int i = 0; i < KeysInput::maxPool; ++i)
            keysPool[(size_t) i].store (i < poolSize ? keys.poolNote (i) : -1, std::memory_order_relaxed);
        pushTrace (t, numSamples);

        if (events.empty() && (bypassed || reader.thru()))
            return;   // the input is the output

        output.clear();
        if (bypassed || reader.thru())
            output.addEvents (midi, 0, numSamples, 0);
        uint32_t ons = 0;
        for (const auto& e : events)
        {
            const juce::uint8 bytes[3] = { e.status, e.data1, e.data2 };
            output.addEvent (bytes, 3, juce::jlimit (0, juce::jmax (0, numSamples - 1), e.sample));
            ons += e.isNoteOn() ? 1u : 0u;
        }
        if (ons > 0)
            notesOut.fetch_add (ons, std::memory_order_relaxed);
        midi.swapWith (output);
    }

    void UnzTableProcessor::pushTrace (const Transport& t, int numSamples)
    {
        if (events.empty())
            return;
        const double spb = t.samplesPerBeat();
        const auto scope = traceFifo.write (events.count);   // as many as fit
        int i = 0;
        const auto put = [&] (int start, int size)
        {
            for (int k = 0; k < size; ++k, ++i)
            {
                const auto& e = events[i];
                trace[(size_t) (start + k)] = { t.ppq + juce::jlimit (0, numSamples, e.sample) / spb, (int16_t) e.note(),
                                                (uint8_t) (e.isNoteOn() ? e.velocity() : 0), e.source };
            }
        };
        put (scope.startIndex1, scope.blockSize1);
        put (scope.startIndex2, scope.blockSize2);
    }

    int UnzTableProcessor::readTrace (TraceNote* dest, int max)
    {
        const auto scope = traceFifo.read (juce::jmin (max, traceFifo.getNumReady()));
        int n = 0;
        for (int k = 0; k < scope.blockSize1; ++k)
            dest[n++] = trace[(size_t) (scope.startIndex1 + k)];
        for (int k = 0; k < scope.blockSize2; ++k)
            dest[n++] = trace[(size_t) (scope.startIndex2 + k)];
        return n;
    }

    juce::AudioProcessorEditor* UnzTableProcessor::createEditor()
    {
        return new UnzTableEditor (*this);
    }

    Mood UnzTableProcessor::moodFromParameters() const
    {
        Mood m;
        reader.readInto (m);
        return m;
    }

    Mood UnzTableProcessor::playingMood() const
    {
        Mood m = moodFromParameters();
        if (reader.keysInput())
        {
            int n = 0;
            while (n < KeysInput::maxPool && keysPool[(size_t) n].load (std::memory_order_relaxed) >= 0)
                ++n;
            for (int i = 0; i < numNoteSlots; ++i)
            {
                auto& slot = m.notes[(size_t) i];
                if (i < n)
                    slot.note = keysPool[(size_t) i].load (std::memory_order_relaxed);
                else
                    slot = { -1, 0.0f };
            }
        }
        return m;
    }

    juce::File UnzTableProcessor::exportFolder()
    {
        return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("UnzTable Exports");
    }

    juce::File UnzTableProcessor::writeExport (juce::String& error)
    {
        ExportRequest request;
        request.bars = exportBars;
        request.bpm = hostBpm.load (std::memory_order_relaxed);
        request.numerator = hostNumerator.load (std::memory_order_relaxed);
        request.denominator = hostDenominator.load (std::memory_order_relaxed);
        auto& random = juce::Random::getSystemRandom();
        request.seed = ((uint64_t) (uint32_t) random.nextInt() << 32) | (uint64_t) (uint32_t) random.nextInt();

        std::unique_ptr<MemoryBuffer> memory;
        if (exportBuffer)
        {
            memory = std::make_unique<MemoryBuffer>();
            copyMemory (*memory);
            if (memory->empty())
            {
                error = "The memory is empty: play with Liv-Mem at 0% to record into it, or export a new variation.";
                return {};
            }
            request.buffer = memory.get();
        }

        const auto seedText = juce::String::toHexString ((juce::int64) request.seed).paddedLeft ('0', 16);
        const juce::String bars = juce::String (request.bars) + (request.bars == 1 ? " bar" : " bars");
        const auto mood = juce::File::createLegalFileName (getMoodName()).trim();
        const juce::String name = juce::String ("UnzTable ") + (mood.isNotEmpty() ? mood + " " : juce::String())
                                + (exportBuffer ? "memory " : "") + bars;
        request.name = name.toStdString();
        const auto song = renderExport (playingMood(), request);
        const auto bytes = writeMidiFile (song);

        auto folder = exportFolder();
        if (! folder.createDirectory())
        {
            error = "Can't make the export folder " + folder.getFullPathName();
            return {};
        }
        const auto dayAgo = juce::Time::getCurrentTime() - juce::RelativeTime::days (1.0);
        for (const auto& old : folder.findChildFiles (juce::File::findFiles, false, "*.mid"))
            if (old.getLastModificationTime() < dayAgo)
                old.deleteFile();

        auto file = folder.getChildFile (name + " " + seedText + ".mid");
        if (! file.replaceWithData (bytes.data(), bytes.size()))
        {
            error = "Can't write " + file.getFullPathName();
            return {};
        }
        exportSeed = request.seed;
        return file;
    }

    //==============================================================================================
    // Moods.

    namespace
    {
        // The mood's value for `p` (0-1): the tree's plain value, snapped to the parameter's
        // steps and range, or the parameter's default where the tree has none.
        float moodValue (const juce::ValueTree& mood, const juce::RangedAudioParameter& p)
        {
            const auto child = mood.getChildWithProperty ("id", p.getParameterID());
            if (child.hasProperty ("value"))
            {
                const double plain = (double) child.getProperty ("value");
                if (std::isfinite (plain))
                {
                    const auto& range = p.getNormalisableRange();
                    return p.convertTo0to1 (juce::jlimit (range.start, range.end, (float) plain));
                }
            }
            return p.getDefaultValue();
        }
    }

    void UnzTableProcessor::setLoadedMood (const juce::ValueTree& mood, const juce::String& name)
    {
        std::vector<float> values;
        values.reserve ((size_t) getParameters().size());
        for (auto* p : getParameters())
        {
            auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p);
            values.push_back (ranged != nullptr && Parameters::isMoodParameter (ranged->getParameterID()) ? moodValue (mood, *ranged) : -1.0f);
        }
        const juce::ScopedLock lock (moodLock);
        loadedMood = std::move (values);
        moodName = name.isNotEmpty() ? name : juce::String ("Init");
    }

    void UnzTableProcessor::applyMood (const juce::ValueTree& mood, const juce::String& name)
    {
        setLoadedMood (mood, name);
        std::vector<float> values;
        {
            const juce::ScopedLock lock (moodLock);
            values = loadedMood;
        }
        const auto& params = getParameters();
        for (int i = 0; i < params.size() && i < (int) values.size(); ++i)
            if (values[(size_t) i] >= 0.0f && std::abs (params[i]->getValue() - values[(size_t) i]) > 1.0e-6f)
                params[i]->setValueNotifyingHost (values[(size_t) i]);
        updateHostDisplay (ChangeDetails().withProgramChanged (true));
    }

    juce::ValueTree UnzTableProcessor::currentMoodTree() const
    {
        juce::ValueTree tree (MoodLibrary::fileTag);
        tree.setProperty ("name", getMoodName(), nullptr);
        tree.setProperty ("version", JucePlugin_VersionString, nullptr);
        for (auto* p : getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged != nullptr && Parameters::isMoodParameter (ranged->getParameterID()))
                tree.appendChild (juce::ValueTree ("PARAM", { { "id", ranged->getParameterID() },
                                                              { "value", ranged->convertFrom0to1 (ranged->getValue()) } }), nullptr);
        return tree;
    }

    juce::ValueTree UnzTableProcessor::loadedMoodTree() const
    {
        juce::ValueTree tree ("Mood");
        const juce::ScopedLock lock (moodLock);
        tree.setProperty ("name", moodName, nullptr);
        const auto& params = getParameters();
        for (int i = 0; i < params.size() && i < (int) loadedMood.size(); ++i)
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (params[i]); ranged != nullptr && loadedMood[(size_t) i] >= 0.0f)
                tree.appendChild (juce::ValueTree ("PARAM", { { "id", ranged->getParameterID() },
                                                              { "value", ranged->convertFrom0to1 (loadedMood[(size_t) i]) } }), nullptr);
        return tree;
    }

    juce::String UnzTableProcessor::getMoodName() const
    {
        const juce::ScopedLock lock (moodLock);
        return moodName;
    }

    juce::String UnzTableProcessor::getMoodAbout() const
    {
        const auto name = getMoodName();
        for (const auto& f : factoryMoods())
            if (name == juce::String (f.name))
                return f.about;
        return {};
    }

    bool UnzTableProcessor::moodEdited() const
    {
        const juce::ScopedLock lock (moodLock);
        const auto& params = getParameters();
        for (int i = 0; i < params.size() && i < (int) loadedMood.size(); ++i)
            if (loadedMood[(size_t) i] >= 0.0f && std::abs (params[i]->getValue() - loadedMood[(size_t) i]) > 1.0e-5f)
                return true;
        return false;
    }

    //==============================================================================================
    void UnzTableProcessor::setSeed (uint64_t s)
    {
        seed.store (s, std::memory_order_relaxed);
        engine->requestReseed (s);
    }

    void UnzTableProcessor::reseed()
    {
        auto& r = juce::Random::getSystemRandom();
        setSeed (((uint64_t) (uint32_t) r.nextInt() << 32) | (uint64_t) (uint32_t) r.nextInt());
    }

    void UnzTableProcessor::getStateInformation (juce::MemoryBlock& destData)
    {
        juce::XmlElement xml (stateType);
        xml.setAttribute ("version", stateVersion);
        xml.setAttribute ("seed", juce::String::toHexString ((juce::int64) getSeed()).paddedLeft ('0', 16));
        if (auto params = parameters.copyState().createXml())
            xml.addChildElement (params.release());

        auto memory = std::make_unique<MemoryBuffer>();
        engine->copyMemory (*memory);
        xml.createNewChildElement ("Memory")->addTextElement (memory->serialize());
        if (uiState.getNumProperties() > 0)
            if (auto ui = uiState.createXml())
                xml.addChildElement (ui.release());
        auto* exportXml = xml.createNewChildElement ("Export");
        exportXml->setAttribute ("bars", exportBars);
        exportXml->setAttribute ("source", exportBuffer ? "buffer" : "live");
        xml.createNewChildElement ("Clock")->setAttribute ("bpm", getClockBpm());
        if (auto mood = loadedMoodTree().createXml())
            xml.addChildElement (mood.release());
        copyXmlToBinary (xml, destData);
    }

    void UnzTableProcessor::setStateInformation (const void* data, int sizeInBytes)
    {
        if (data == nullptr || sizeInBytes <= 0)
            return;
        const auto xml = getXmlFromBinary (data, sizeInBytes);
        if (xml == nullptr || ! xml->hasTagName (stateType))
            return;

        // The parameters: those the state has; any it lacks (an older state) take their defaults.
        juce::ValueTree restored (parameters.state.getType());
        if (auto* p = xml->getChildByName (parameters.state.getType()))
            restored = juce::ValueTree::fromXml (*p);
        for (auto* param : getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
            {
                const auto id = ranged->getParameterID();
                if (! restored.getChildWithProperty ("id", id).isValid())
                    restored.appendChild (juce::ValueTree ("PARAM", { { "id", id }, { "value", ranged->convertFrom0to1 (ranged->getDefaultValue()) } }), nullptr);
            }
        parameters.replaceState (restored);

        // The seed, then the buffer (empty when the state has none).
        const auto seedText = xml->getStringAttribute ("seed");
        if (seedText.length() == 16 && seedText.containsOnly ("0123456789abcdefABCDEF"))
            setSeed ((uint64_t) seedText.getHexValue64());
        else if (seedText.isEmpty())
            setSeed (StreamGenerator::defaultSeed);

        if (auto* ui = xml->getChildByName (uiState.getType()))
            uiState.copyPropertiesFrom (juce::ValueTree::fromXml (*ui), nullptr);
        const auto* exportXml = xml->getChildByName ("Export");
        setExportBars (exportXml != nullptr ? exportXml->getIntAttribute ("bars", 4) : 4);
        setExportsBuffer (exportXml != nullptr && exportXml->getStringAttribute ("source") == "buffer");
        const auto* clockXml = xml->getChildByName ("Clock");
        setClockBpm (clockXml != nullptr ? clockXml->getDoubleAttribute ("bpm", defaultClockBpm) : defaultClockBpm);
        if (auto* moodXml = xml->getChildByName ("Mood"))
        {
            const auto mood = juce::ValueTree::fromXml (*moodXml);
            setLoadedMood (mood, mood.getProperty ("name", "Init").toString());
        }
        else
        {
            setLoadedMood (MoodLibrary::factoryTree (0), "Init");   // a state from before moods
        }

        auto memory = std::make_unique<MemoryBuffer>();
        if (auto* m = xml->getChildByName ("Memory"))
        {
            std::string error;
            if (MemoryBuffer::parse (m->getAllSubText().toStdString(), *memory, error))
                engine->restoreMemory (*memory);
        }
        else
        {
            engine->restoreMemory (*memory);
        }
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new unztable::UnzTableProcessor();
}
