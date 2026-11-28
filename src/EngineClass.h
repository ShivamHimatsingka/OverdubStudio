// Included at the end of Engine.h.
//
// The engine renders every track's chain (source, instrument, effects, fader) on its own,
// so the chains can run side by side on several processor cores. Buses are mixed afterwards
// in order, and the main output last.
//
//   message thread:  edits `tracks`, then builds a new RenderPlan and swaps it in
//   audio thread:    takes the current plan, hands the track chains to the worker pool,
//                    then sums into buses and the main output
//
// Processors are shared between the model and the plans, and old plans are kept by the
// message thread until the audio thread has let go of them, so a plug-in is never destroyed
// on the audio thread.

/** Tells plug-ins the tempo and position, for tempo-synced effects and instruments. */
class EnginePlayHead : public juce::AudioPlayHead
{
public:
    explicit EnginePlayHead (Transport& t) : transport (t) {}
    double rate = 48000;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        const auto& bi = transport.info;
        const double beat = bi.numSegs > 0 ? bi.seg[0].b0 : bi.beat;
        if (bi.map == nullptr) return {};
        const auto& m = *bi.map;
        const double sec = m.secondsAtBeat (beat);
        p.setBpm (m.bpmAtBeat (beat));
        p.setPpqPosition (beat);
        p.setPpqPositionOfLastBarStart (m.barFloorBeat (beat));
        p.setTimeInSeconds (sec);
        p.setTimeInSamples ((juce::int64) (sec * rate));
        p.setIsPlaying (bi.playing);
        p.setIsLooping (transport.cycleOn.load());
        p.setTimeSignature (TimeSignature { m.numAt (beat), m.denAt (beat) });
        return p;
    }
private:
    Transport& transport;
};

class Engine : private juce::AudioIODeviceCallback, private juce::Thread
{
public:
    juce::AudioDeviceManager deviceManager;
    juce::AudioPluginFormatManager formats;
    juce::KnownPluginList known;
    Transport transport;
    /** Loudness of the main output (momentary, short-term, highest true peak since the last reset). Reset when playback starts or the readout is clicked. */
    std::atomic<float> lufsM { -200.0f }, lufsS { -200.0f }, truePeakDb { -200.0f };
    std::atomic<bool> loudnessResetRequested { false };
    void resetLoudness() { loudnessResetRequested = true; }
    std::atomic<float> masterGain { 0.8f }, masterPeak { 0 }, masterPeakL { 0 }, masterPeakR { 0 };
    std::atomic<double> recFromBeat { -1.0e9 }, recToBeat { 1.0e9 };   // audio is written only between these positions (count-in, punch)
    std::function<void()> onPluginListChanged, onEffectsLoaded;
    std::function<void (juce::AudioProcessor*)> onBypassToggle;
    std::function<std::vector<std::pair<int, juce::String>>()> sidechainSources;                 // every track that may drive a side chain
    std::function<int (juce::AudioProcessor*)> sidechainOf;
    std::function<void (juce::AudioProcessor*, int)> onSidechainPick;
    static constexpr int masterId = -1;
    static inline bool autoScan = true;
    double offlineRate = 48000;

    Engine() : juce::Thread ("Plug-in scan"), playHead (transport)
    {
        for (auto& p : inPeaks) p.store (0.0f);
        juce::addDefaultFormatsToManager (formats);
        audioFormats.registerBasicFormats();
        recThread.startThread();
        {
            auto sc = std::make_unique<OutOfProcessScanner>();
            scannerIpc = sc.get();
            known.setCustomScanner (std::move (sc));
        }
        dataDir().createDirectory();
        recoverFromCrash();
        if (auto xml = juce::parseXML (pluginListFile())) known.recreateFromXml (*xml);

        deviceManager.initialiseWithDefaultDevices (0, 2);
        if (auto* dev = deviceManager.getCurrentAudioDevice())
        {
            auto setup = deviceManager.getAudioDeviceSetup();
            if (setup.bufferSize > 256) { setup.bufferSize = 256; deviceManager.setAudioDeviceSetup (setup, true); }
            sampleRate = dev->getCurrentSampleRate();
            blockSize = dev->getCurrentBufferSizeSamples();
        }
        prepRate = sampleRate; prepBlock = juce::jmax (64, blockSize);
        {
            // the main output is a bus of its own, so it can carry effects (a limiter, an EQ...)
            Track m; m.id = masterId; m.kind = Track::Bus;
            addTrack (m);
            tracks[masterId].strip->gain = 1.0f;
        }
        setThreads (0);
        deviceManager.addAudioCallback (this);
        deviceWatch.e = this; deviceManager.addChangeListener (&deviceWatch);

        // the scan carries on from where it stopped until it has once run to the end
        if (autoScan && ! scanDoneFile().existsAsFile()) startScan();
    }

    ~Engine() override
    {
        *alive = false;
        stopRecording();
        peakPool.removeAllJobs (true, 3000);
        stretchPool.removeAllJobs (true, 10000);
        recThread.stopThread (2000);
        signalThreadShouldExit();
        scannerIpc->abort();
        stopThread (4000);
        windows.clear();
        deviceManager.removeChangeListener (&deviceWatch);
        deviceManager.removeAudioCallback (this);
        pool.reset();
        livePlan.store (nullptr);
        plan.reset();
        retiredPlans.clear();
        tracks.clear();
    }

    static juce::File dataDir()
    {
        auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
       #if JUCE_MAC
        base = base.getChildFile ("Application Support");
       #endif
        return base.getChildFile ("OverdubStudio");
    }
    static juce::File pluginListFile() { return dataDir().getChildFile ("plugins.xml"); }
    static juce::File scanDoneFile() { return dataDir().getChildFile ("scan-complete.txt"); }
    void savePluginList() { if (auto xml = known.createXml()) xml->writeTo (pluginListFile()); }

    // ---------- plug-in scanning (background thread + helper process) ----------
    void startScan() { if (! isThreadRunning()) startThread(); }
    bool isScanning() const { return isThreadRunning(); }
    juce::String scanStatus() const { const juce::ScopedLock sl (statusLock); return status; }

    // ---------- processing threads ----------
    /** How many threads render tracks. 0 = choose automatically; 1 = everything on the audio thread. */
    void setThreads (int wanted)
    {
        const int cores = juce::jmax (1, juce::SystemStats::getNumCpus());
        const int n = wanted <= 0 ? juce::jlimit (1, 8, cores - 2) : juce::jlimit (1, juce::jmin (16, cores), wanted);
        threadSetting = wanted;
        if (pool != nullptr && pool->size() == n - 1) return;
        const bool running = attached;
        if (running) deviceManager.removeAudioCallback (this);
        pool.reset();
        if (n > 1) pool = std::make_unique<Pool> (*this, n - 1);
        if (running) deviceManager.addAudioCallback (this);
    }
    int threadSetting = 0;
    int threadsInUse() const { return pool != nullptr ? pool->size() + 1 : 1; }

    // ---------- tracks ----------
    void addTrack (const Track& t)
    {
        if (tracks.count (t.id)) return;
        Chain c;
        c.kind = t.kind; c.id = t.id;
        c.strip = std::make_shared<TrackStrip> (transport);
        c.scratch = std::make_shared<Scratch> (2);
        prepare (*c.strip);
        if (t.kind == Track::Audio) { c.audio = std::make_shared<AudioTrackSource> (transport); prepare (*c.audio); }
        else if (t.kind == Track::Instrument)
        {
            c.source = std::make_shared<TrackSource> (transport); prepare (*c.source);
            c.inst = makeDefaultInstrument(); prepare (*c.inst); c.instSerial = true;
        }
        tracks[t.id] = c;
        rebuildPlan();

        const int id = t.id;
        if (t.kind == Track::Instrument && t.hasInstrument)
            loadSlot (t.instrument, [this, id] (std::unique_ptr<juce::AudioProcessor> inst)
            {
                if (inst != nullptr && tracks.count (id)) { replaceInstrument (id, std::move (inst)); if (onEffectsLoaded) onEffectsLoaded(); }
            });
        // effects load one after another so they keep their order even when some take longer to open
        loadEffects (id, std::make_shared<std::vector<PluginSlot>> (t.fx), 0);
    }

    void removeTrack (int id)
    {
        auto it = tracks.find (id);
        if (it == tracks.end() || id == masterId) return;
        clearParamAutomation();
        closeWindowsFor (it->second.inst.get());
        for (auto& f : it->second.fx) closeWindowsFor (f.p.get());
        for (auto& kv : tracks) { kv.second.sends.erase (id); if (kv.second.output == id) kv.second.output = 0; }
        tracks.erase (it);
        rebuildPlan();
    }

    void removeAllTracks()
    {
        std::vector<int> ids;
        for (auto& kv : tracks) ids.push_back (kv.first);
        for (int id : ids) removeTrack (id);
        resetMaster ({});
    }

    /** Replaces the effects on the main output. */
    void resetMaster (const std::vector<PluginSlot>& fx)
    {
        clearParamAutomation();
        auto& m = tracks[masterId];
        for (auto& f : m.fx) closeWindowsFor (f.p.get());
        m.fx.clear();
        rebuildPlan();
        loadEffects (masterId, std::make_shared<std::vector<PluginSlot>> (fx), 0);
    }

    bool hasTrack (int id) const { return tracks.count (id) > 0; }
    std::vector<int> trackIds() const { std::vector<int> v; for (auto& kv : tracks) if (kv.first != masterId) v.push_back (kv.first); return v; }

    TrackSource* source (int id) { auto it = tracks.find (id); return it == tracks.end() ? nullptr : it->second.source.get(); }
    TrackStrip* strip (int id) { auto it = tracks.find (id); return it == tracks.end() ? nullptr : it->second.strip.get(); }
    AudioTrackSource* audioSource (int id) { auto it = tracks.find (id); return it == tracks.end() ? nullptr : it->second.audio.get(); }

    // ---------- sends and routing ----------
    /** Makes the engine's sends for a track match the list given (bus id, level). */
    void setSends (int id, const std::vector<Send>& wanted)
    {
        auto it = tracks.find (id);
        if (it == tracks.end() || it->second.kind == Track::Bus) return;
        auto& c = it->second;
        bool changed = false;
        for (auto s = c.sends.begin(); s != c.sends.end();)
        {
            const int bus = s->first;
            const bool keep = std::any_of (wanted.begin(), wanted.end(), [bus] (const Send& w) { return w.bus == bus; }) && isBus (bus);
            if (keep) ++s; else { c.sendPre.erase (s->first); s = c.sends.erase (s); changed = true; }
        }
        for (auto& w : wanted)
        {
            if (! isBus (w.bus) || w.bus == masterId) continue;
            auto found = c.sends.find (w.bus);
            if (found == c.sends.end()) { found = c.sends.emplace (w.bus, std::make_shared<std::atomic<float>> (w.level)).first; c.sendPre[w.bus] = std::make_shared<std::atomic<bool>> (w.pre); changed = true; }
            if (! sendAutomated.count ({ id, w.bus })) found->second->store (w.level);
            if (c.sendPre[w.bus]->load() != w.pre) { c.sendPre[w.bus]->store (w.pre); changed = true; }
        }
        if (changed) rebuildPlan();
    }

    // ---------- send-level automation: a send level shown to the automation lanes as an ordinary parameter (fader position 0..1) ----------
    struct SendParam : juce::AudioProcessorParameter
    {
        std::shared_ptr<std::atomic<float>> level;
        float getValue() const override { return std::cbrt (juce::jlimit (0.0f, 1.4f, level->load()) / 1.4f); }
        void setValue (float v) override { level->store (1.4f * v * v * v); }
        float getDefaultValue() const override { return 0.5f; }
        juce::String getName (int) const override { return "Send level"; }
        juce::String getLabel() const override { return {}; }
        float getValueForText (const juce::String&) const override { return 0.5f; }
    };
    std::map<std::pair<int, int>, std::unique_ptr<SendParam>> sendParams;
    std::set<std::pair<int, int>> sendAutomated;
    juce::AudioProcessorParameter* sendParam (int trackId, int busId)
    {
        auto it = tracks.find (trackId);
        if (it == tracks.end()) return nullptr;
        auto s = it->second.sends.find (busId);
        if (s == it->second.sends.end()) return nullptr;
        auto& slot = sendParams[{ trackId, busId }];
        if (slot == nullptr || slot->level != s->second) { slot = std::make_unique<SendParam>(); slot->level = s->second; }
        return slot.get();
    }
    void setSendsAutomated (std::set<std::pair<int, int>> s) { sendAutomated = std::move (s); }

    // ---------- control room: monitor level, dim, mono, talkback and listening to one channel (AFL / PFL) ----------
    std::atomic<float> monitorLevel { 1.0f };
    std::atomic<bool> monitorDim { false }, monitorMono { false }, talkback { false };
    std::atomic<int> listenTrack { 0 }, listenPreId { 0 };      // listenTrack: the channel heard alone (0 = off)
    void setListen (int id, bool preFader) { listenPreId = preFader ? id : 0; listenTrack = id; if (preFader) rebuildPlan(); }

    /** Where a track's output goes: 0 = main output, otherwise a bus. */
    void setOutput (int id, int busId)
    {
        auto it = tracks.find (id);
        if (it == tracks.end() || id == masterId) return;
        if (busId != 0 && (! isBus (busId) || busId == id || busId == masterId)) busId = 0;
        if (it->second.output == busId) return;
        it->second.output = busId;
        rebuildPlan();
    }

    // ---------- MIDI outputs and clock ----------
    MidiOutRouter& midiOut() { return midiRouter; }
    /** Sends a track's MIDI to an output device (empty identifier = none). channel 0 keeps the track's own channel. */
    void setTrackMidiOut (int id, const juce::String& device, int channel)
    {
        auto it = tracks.find (id);
        if (it == tracks.end() || it->second.source == nullptr) return;
        it->second.source->router = &midiRouter;
        it->second.source->extChannel = channel;
        it->second.source->extSlot = midiRouter.slotFor (device);
    }
    void setClockDevice (const juce::String& device, bool clock = true, bool mtc = false) { sendClockPulses = clock; sendMtc = mtc; clockSlot = midiRouter.slotFor (device); }
    bool clockActive() const { return clockSlot.load() >= 0; }

    // ---------- instruments and effects ----------
    /** Loads a SoundFont (.sf2) or DLS bank into the system's built-in sound module on a track (macOS). Returns false if it is refused. */
    bool setSoundBank (int id, const juce::File& bank)
    {
       #if defined (__APPLE__)
        auto* p = instrumentProcessor (id);
        auto* api = dynamic_cast<juce::AudioPluginInstance*> (p);
        if (api == nullptr || bank == juce::File() || ! bank.existsAsFile()) return false;
        auto* client = api->getAudioUnitClient();
        if (client == nullptr) return false;
        auto unit = client->getAudioUnitHandle();
        if (unit == nullptr) return false;
        CFURLRef url = CFURLCreateFromFileSystemRepresentation (kCFAllocatorDefault, (const UInt8*) bank.getFullPathName().toRawUTF8(), (CFIndex) bank.getFullPathName().getNumBytesAsUTF8(), false);
        if (url == nullptr) return false;
        const OSStatus st = AudioUnitSetProperty (unit, kMusicDeviceProperty_SoundBankURL, kAudioUnitScope_Global, 0, &url, sizeof (url));
        CFRelease (url);
        if (st == noErr) appliedBank[id] = bank.getFullPathName();
        return st == noErr;
       #else
        juce::ignoreUnused (id, bank);
        return false;
       #endif
    }
    juce::String bankOf (int id) const { auto it = appliedBank.find (id); return it == appliedBank.end() ? juce::String() : it->second; }
    void forgetBank (int id) { appliedBank.erase (id); }
    static void restoreState (juce::AudioProcessor* p, const juce::String& state)
    {
        juce::MemoryBlock mb;
        if (p != nullptr && state.isNotEmpty() && mb.fromBase64Encoding (state)) p->setStateInformation (mb.getData(), (int) mb.getSize());
    }
    void replaceInstrument (int id, std::unique_ptr<juce::AudioProcessor> p) { setInstrument (id, std::shared_ptr<juce::AudioProcessor> (p.release())); }
    void useBuiltIn (int id)
    {
        if (! tracks.count (id)) return;
        setInstrument (id, makeDefaultInstrument(), true);
    }

    // ---------- crash protection: a plug-in that took the program down while loading or running stays off until it is re-enabled ----------
    std::set<juce::String> disabledPlugins;       // names and identifiers
    std::set<juce::String> loadingNow;
    juce::String crashedPlugin;                   // set at start-up if the last run ended in a crash
    static juce::File disabledFile() { return dataDir().getChildFile ("disabled-plugins.txt"); }
    static juce::File loadingFile() { return dataDir().getChildFile ("loading.txt"); }
    void saveDisabled() { disabledFile().replaceWithText (juce::StringArray (juce::StringArray::fromTokens (juce::String (), " ", "")).joinIntoString ("\n")); juce::StringArray l; for (auto& s : disabledPlugins) l.add (s); disabledFile().replaceWithText (l.joinIntoString ("\n")); }
    void recoverFromCrash()
    {
        for (auto& l : juce::StringArray::fromLines (disabledFile().loadFileAsString())) if (l.trim().isNotEmpty()) disabledPlugins.insert (l.trim());
        if (loadingFile().existsAsFile())                                   // the program ended while a plug-in was being loaded
        {
            for (auto& l : juce::StringArray::fromLines (loadingFile().loadFileAsString())) if (l.trim().isNotEmpty()) { disabledPlugins.insert (l.trim()); crashedPlugin = l.trim(); }
            loadingFile().deleteFile(); saveDisabled();
        }
        if (CrashGuard::crashFile().existsAsFile())                         // it ended while a plug-in was making sound
        {
            const auto who = CrashGuard::crashFile().loadFileAsString().upToFirstOccurrenceOf ("\n", false, false).trim();
            if (who.isNotEmpty() && who != "Channel Strip" && ! who.startsWith ("Overdub")) { disabledPlugins.insert (who); crashedPlugin = who; saveDisabled(); }
            CrashGuard::crashFile().deleteFile();
        }
    }
    // ---------- plug-ins in their own process ----------
    std::atomic<bool> sandboxPlugins { true };
    std::function<void (const juce::String& plugin, bool restarted)> onPluginCrash;     // message thread
    bool isDisabled (const juce::PluginDescription& d) const { return disabledPlugins.count (d.name) || disabledPlugins.count (d.createIdentifierString()); }
    void enableAllPlugins() { disabledPlugins.clear(); disabledFile().deleteFile(); crashedPlugin = {}; }
    /** Creates a plug-in, leaving a note on disk while it loads so that a crash during loading is remembered. */
    void guardedCreate (const juce::PluginDescription& d, std::function<void (std::unique_ptr<juce::AudioPluginInstance>, const juce::String&)> then)
    {
        if (isDisabled (d)) { then (nullptr, d.name + " is switched off because it stopped the program last time. Use Help > Re-enable Plug-ins to turn it back on."); return; }
        if (sandboxPlugins.load())
        {
            const juce::String text = d.pluginFormatName == "OverdubBuiltin" ? d.fileOrIdentifier : d.createXml()->toString (juce::XmlElement::TextFormat().singleLine()).replace ("\n", " ");
            juce::MessageManager::callAsync ([this, d, text, then]
            {
                juce::String err;
                auto p = RemotePluginProxy::create (d, text, prepRate, prepBlock, err);
                if (p == nullptr) { then (nullptr, d.name + " could not be started in its own process: " + err); return; }
                p->onLatencyChanged = [this] { rebuildPlan(); };           // the plug-in changed its delay: delay compensation is worked out again
                p->onCrash = [this] (const juce::String& who, bool restarted)
                {
                    if (! restarted) disabledPlugins.insert (who);
                    if (onPluginCrash) onPluginCrash (who, restarted);
                };
                then (std::move (p), {});
            });
            return;
        }
        const auto key = d.name;
        loadingNow.insert (key);
        { juce::StringArray l; for (auto& s : loadingNow) l.add (s); loadingFile().replaceWithText (l.joinIntoString ("\n")); }
        formats.createPluginInstanceAsync (d, prepRate, prepBlock, [this, key, then] (std::unique_ptr<juce::AudioPluginInstance> inst, const juce::String& err)
        {
            loadingNow.erase (key);
            if (loadingNow.empty()) loadingFile().deleteFile();
            then (std::move (inst), err);
        });
    }

    // ---------- plug-in programs (factory presets) and latency ----------
    int numPrograms (int trackId, int slot) { auto* p = slotProcessor (trackId, slot); return p != nullptr ? p->getNumPrograms() : 0; }
    juce::String programName (int trackId, int slot, int i) { auto* p = slotProcessor (trackId, slot); return p != nullptr ? p->getProgramName (i) : juce::String(); }
    bool selectProgram (int trackId, int slot, int i)
    {
        auto* p = slotProcessor (trackId, slot);
        if (p == nullptr || i < 0 || i >= p->getNumPrograms()) return false;
        p->setCurrentProgram (i);
        return true;
    }
    int slotLatency (int trackId, int slot) { auto* p = slotProcessor (trackId, slot); return p != nullptr ? p->getLatencySamples() : 0; }

    // ---------- audio device recovery: if the device goes away (unplugged, sleep), switch to the system default ----------
    struct DeviceWatch : juce::ChangeListener { Engine* e = nullptr; void changeListenerCallback (juce::ChangeBroadcaster*) override { if (e != nullptr) e->recoverDevice(); } } deviceWatch;
    bool recoverDevice()
    {
        if (deviceManager.getCurrentAudioDevice() != nullptr) return true;
        const auto err = deviceManager.initialiseWithDefaultDevices (0, 2);
        return err.isEmpty() && deviceManager.getCurrentAudioDevice() != nullptr;
    }

    void useInstrument (int id, const juce::PluginDescription& d, std::function<void (bool, juce::String)> done)
    {
        guardedCreate (d,
            [this, id, done] (std::unique_ptr<juce::AudioPluginInstance> inst, const juce::String& err)
            {
                if (inst == nullptr || ! tracks.count (id)) { done (false, err); return; }
                replaceInstrument (id, std::move (inst));
                done (true, {});
            });
    }

    void addEffect (int id, const juce::PluginDescription& d, std::function<void (bool, juce::String)> done)
    {
        guardedCreate (d,
            [this, id, done] (std::unique_ptr<juce::AudioPluginInstance> inst, const juce::String& err)
            {
                if (inst == nullptr || ! tracks.count (id)) { done (false, err); return; }
                appendEffect (id, std::move (inst));
                done (true, {});
            });
    }

    void loadEffects (int id, std::shared_ptr<std::vector<PluginSlot>> slots, size_t k)
    {
        if (k >= slots->size()) return;
        auto flag = alive;
        loadSlot ((*slots)[k], [this, flag, id, slots, k] (std::unique_ptr<juce::AudioProcessor> inst)
        {
            if (! flag->load() || ! tracks.count (id)) return;
            if (inst == nullptr) inst = std::make_unique<BusInput>();     // keeps slot numbers lined up when a plug-in is missing
            appendEffect (id, std::move (inst));
            if (onEffectsLoaded) onEffectsLoaded();
            loadEffects (id, slots, k + 1);
        });
    }

    /** Adds one of the effects that come with the app. */
    bool addBuiltinEffect (int id, const juce::String& name)
    {
        auto p = Builtin::create (name);
        if (p == nullptr || ! tracks.count (id)) return false;
        appendEffect (id, std::move (p));
        return true;
    }

    void moveEffect (int id, int from, int to)
    {
        if (! tracks.count (id)) return;
        auto& fx = tracks[id].fx;
        if (from < 0 || to < 0 || from >= (int) fx.size() || to >= (int) fx.size() || from == to) return;
        auto f = fx[(size_t) from];
        fx.erase (fx.begin() + from);
        fx.insert (fx.begin() + to, f);
        rebuildPlan();
    }

    void removeEffect (int id, int index)
    {
        clearParamAutomation();
        if (! tracks.count (id)) return;
        auto& fx = tracks[id].fx;
        if (index < 0 || index >= (int) fx.size()) return;
        closeWindowsFor (fx[(size_t) index].p.get());
        fx.erase (fx.begin() + index);
        rebuildPlan();
    }

    /** Makes a track's signal (before its fader) the side-chain input of an effect. Returns false if the effect has no side-chain input. */
    bool setSidechain (int id, int index, int sourceTrack)
    {
        auto it = tracks.find (id);
        if (it == tracks.end() || index < 0 || index >= (int) it->second.fx.size()) return false;
        auto& f = it->second.fx[(size_t) index];
        if (! supportsSidechain (id, index)) { if (f.sc->load() != 0) { f.sc->store (0); rebuildPlan(); } return false; }
        if (sourceTrack != 0 && ! tracks.count (sourceTrack) && sourceTrack != masterId) sourceTrack = 0;
        if (f.sc->load() == sourceTrack) return true;
        if (sourceTrack != 0)
            if (auto* p = f.p.get(); dynamic_cast<BuiltinFx*> (p) == nullptr && p->getTotalNumInputChannels() < 4)
            {
                p->suspendProcessing (true);
                if (auto* b = p->getBus (true, 1)) b->enable();
                prepare (*p);
                p->suspendProcessing (false);
            }
        f.sc->store (sourceTrack);
        rebuildPlan();
        return true;
    }
    bool supportsSidechain (int id, int index)
    {
        auto it = tracks.find (id);
        if (it == tracks.end() || index < 0 || index >= (int) it->second.fx.size()) return false;
        auto* p = it->second.fx[(size_t) index].p.get();
        if (auto* b = dynamic_cast<BuiltinFx*> (p)) return b->useSidechain();
        return p->getBusCount (true) > 1;
    }

    void setBypass (int id, int index, bool bypassed)
    {
        if (! tracks.count (id)) return;
        auto& fx = tracks[id].fx;
        if (index < 0 || index >= (int) fx.size() || fx[(size_t) index].bypass->load() == bypassed) return;
        fx[(size_t) index].bypass->store (bypassed);
        rebuildPlan();      // latency compensation depends on which effects are running
    }

    juce::AudioProcessor* instrumentProcessor (int id)
    {
        auto it = tracks.find (id);
        return it == tracks.end() ? nullptr : it->second.inst.get();
    }
    juce::AudioProcessor* effectProcessor (int id, int index)
    {
        auto it = tracks.find (id);
        if (it == tracks.end() || index < 0 || index >= (int) it->second.fx.size()) return nullptr;
        return it->second.fx[(size_t) index].p.get();
    }
    juce::AudioProcessor* slotProcessor (int id, int slot) { return slot < 0 ? instrumentProcessor (id) : effectProcessor (id, slot); }

    static juce::String stateOf (juce::AudioProcessor* p)
    {
        if (p == nullptr) return {};
        juce::MemoryBlock mb;
        p->getStateInformation (mb);
        return mb.toBase64Encoding();
    }

    /** Finds which channel and effect slot a processor sits in. */
    bool locateEffect (juce::AudioProcessor* p, int& trackId, int& slot)
    {
        for (auto& kv : tracks)
            for (size_t i = 0; i < kv.second.fx.size(); ++i)
                if (kv.second.fx[i].p.get() == p) { trackId = kv.first; slot = (int) i; return true; }
        return false;
    }

    // ---------- plug-in windows ----------
    void showEditor (juce::AudioProcessor* p, const juce::String& title)
    {
        if (p == nullptr) return;
        if (auto* rp = dynamic_cast<RemotePluginProxy*> (p)) { rp->showRemoteEditor (true); return; }        // the helper process owns the window
        for (auto* w : windows) if (&w->processor == p) { w->setVisible (true); w->toFront (true); return; }
        int trackId = 0, slot = 0;
        std::function<bool()> bypassed;
        std::function<void()> toggle;
        if (locateEffect (p, trackId, slot))
        {
            bypassed = [this, p] { int t = 0, s = 0; return locateEffect (p, t, s) && tracks[t].fx[(size_t) s].bypass->load(); };
            toggle = [this, p] { if (onBypassToggle) onBypassToggle (p); };
            if (auto* bf = dynamic_cast<BuiltinFx*> (p))
            {
                bf->hostBypassed = bypassed; bf->hostToggle = toggle;
                if (supportsSidechain (trackId, slot) && sidechainSources && onSidechainPick)
                {
                    bf->scSources = sidechainSources;
                    bf->scCurrent = [this, p] { return sidechainOf ? sidechainOf (p) : 0; };
                    bf->scPick = [this, p] (int src) { onSidechainPick (p, src); };
                }
            }
        }
        windows.add (new PluginWindow (*p, title, bypassed, toggle, [this] (PluginWindow* w) { windows.removeObject (w); }));
    }
    int windowCount() const { return windows.size(); }
    PluginWindow* windowAt (int i) const { return windows[i]; }
    bool anyWindowVisible() const { for (auto* w : windows) if (w->isVisible()) return true; return false; }
    void setWindowsVisible (bool show) { for (auto* w : windows) w->setVisible (show); }

    double cpuLoad() const { return deviceManager.getCpuUsage(); }
    /** "44.1 kHz  256 smp  Built-in Output" for the status area. */
    juce::String deviceSummary() const
    {
        auto* d = deviceManager.getCurrentAudioDevice();
        if (d == nullptr) return "No audio device";
        juce::String s = juce::String (d->getCurrentSampleRate() / 1000.0, 1) + " kHz  " + juce::String (d->getCurrentBufferSizeSamples()) + " smp  " + d->getName();
        if (const int x = d->getXRunCount(); x > 0) s = juce::String (x) + " dropouts  " + s;
        return s;
    }
    int xruns() const { if (auto* d = deviceManager.getCurrentAudioDevice()) return d->getXRunCount(); return 0; }
    double getSampleRate() const { return sampleRate; }

    // ---------- plug-in parameter automation ----------
    struct ParamLane { juce::AudioProcessorParameter* param; std::shared_ptr<const AutoCurve> curve; };
    void setParamAutomation (std::vector<ParamLane> lanes)
    {
        auto next = std::make_shared<const std::vector<ParamLane>> (std::move (lanes));
        std::shared_ptr<const std::vector<ParamLane>> old;
        {
            const juce::SpinLock::ScopedLockType sl (paramLock);
            old = paramLanes; paramLanes = next;
        }
        retiredLanes.push_back (old);
        if (retiredLanes.size() > 8) retiredLanes.erase (retiredLanes.begin());
    }
    void clearParamAutomation() { setParamAutomation ({}); }
    /** Message thread, about 30 times a second: lets editors and host UIs follow parameters that the audio thread changed. */
    void notifyAutomatedParameters()
    {
        if (! paramsDirty.exchange (false)) return;
        std::shared_ptr<const std::vector<ParamLane>> lanes;
        { const juce::SpinLock::ScopedLockType sl (paramLock); lanes = paramLanes; }
        if (lanes != nullptr) for (auto& l : *lanes) l.param->sendValueChangedMessageToListeners (l.param->getValue());
    }

    // ---------- audio files ----------
    /** Loads an audio file into memory (once) and returns it; nullptr if it cannot be read. */
    std::shared_ptr<const AudioData> audioData (const juce::String& path)
    {
        juce::File file (path);
        auto it = audioCache.find (path);
        // a file that was replaced or rewritten since it was read is read again
        if (it != audioCache.end() && audioStamp[path] == file.getSize() * 1000003LL + file.getLastModificationTime().toMilliseconds()) return it->second;
        std::shared_ptr<AudioData> d;
        std::unique_ptr<juce::AudioFormatReader> reader (audioFormats.createReaderFor (file));
        if (reader != nullptr && reader->lengthInSamples > 1)
        {
            d = std::make_shared<AudioData>();
            d->sr = reader->sampleRate;
            d->length = reader->lengthInSamples;
            d->channels = juce::jlimit (1, 2, (int) reader->numChannels);
            const int chs = d->channels;
            const size_t peakCount = (size_t) (d->length / AudioData::peakStep + 1);
            if ((juce::int64) d->length * chs * 4 <= (juce::int64) 64 * 1024 * 1024)        // small: keep it in memory
            {
                const int len = (int) d->length;
                d->buf.setSize (chs, len);
                reader->read (&d->buf, 0, len, 0, true, chs > 1);
                d->peaks.assign (peakCount, 0.0f);
                for (int c = 0; c < chs; ++c)
                {
                    const float* p = d->buf.getReadPointer (c);
                    for (int i = 0; i < len; ++i) { auto& pk = d->peaks[(size_t) (i / AudioData::peakStep)]; pk = juce::jmax (pk, std::abs (p[i])); }
                }
                d->peaksReady = true;
            }
            else                                                                              // large: stream it, draw peaks from a cache
            {
                d->stream = std::make_unique<AudioData::Stream> (std::move (reader), chs, d->length, streamLoader, audioBlocks);
                d->stream->synchronous.store (streamsSynchronous);
                d->peaks.assign (peakCount, 0.0f);
                peakPool.addJob (new PeakJob (d, file, peakCacheFile (file), audioFormats), true);
            }
        }
        audioCache[path] = d;
        audioStamp[path] = file.getSize() * 1000003LL + file.getLastModificationTime().toMilliseconds();
        return d;
    }

    // ---------- stretched audio ----------
    std::function<void()> onStretchReady;       // message thread: something finished rendering, push the song to the engine again

    /** The stretched version of a piece of audio, or nullptr while it is still being rendered (it is started now and onStretchReady fires when done). */
    std::shared_ptr<const AudioData> stretched (const juce::String& key, std::function<std::shared_ptr<AudioData>()> make)
    {
        {
            const juce::ScopedLock sl (stretchLock);
            auto it = stretchCache.find (key);
            if (it != stretchCache.end()) return it->second;
            if (stretchPending.count (key)) return nullptr;
            stretchPending.insert (key);
        }
        auto flag = alive;
        stretchPool.addJob ([this, key, make, flag]
        {
            auto result = make();
            {
                const juce::ScopedLock sl (stretchLock);
                stretchPending.erase (key);
                if (result != nullptr)
                {
                    size_t bytes = 0;
                    for (auto& kv : stretchCache) bytes += kv.second != nullptr ? (size_t) kv.second->buf.getNumChannels() * (size_t) kv.second->buf.getNumSamples() * 4 : 0;
                    if (bytes > (size_t) 1536 * 1024 * 1024) stretchCache.clear();           // old renders go; clips that use them keep their copy
                    stretchCache[key] = result;
                }
            }
            juce::MessageManager::callAsync ([this, flag] { if (flag->load() && onStretchReady) onStretchReady(); });
        });
        return nullptr;
    }
    bool stretchBusy() const { const juce::ScopedLock sl (stretchLock); return ! stretchPending.empty(); }
    int stretchPendingCount() const { const juce::ScopedLock sl (stretchLock); return (int) stretchPending.size(); }
    /** Blocks (message thread) until every stretch job is done; used before a bounce. */
    bool waitForStretch (int timeoutMs)
    {
        const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
        while (stretchBusy() && juce::Time::getMillisecondCounter() < end) juce::Thread::sleep (20);
        return ! stretchBusy();
    }

    /** Message thread: has the audio at this song position started loading? Call after moving the playhead so streamed files are ready. */
    void prefetch (double beat, double seconds = 4.0)
    {
        const auto m = transport.currentMap();
        const double sec = m->secondsAtBeat (beat);
        for (auto& kv : tracks) if (kv.second.audio != nullptr) kv.second.audio->prefetch (sec, seconds);
    }

    /** Bytes of streamed audio in memory right now, and how many files are streamed. */
    size_t streamedBytes() const { return streamLoader.residentBytes(); }
    int streamedFiles() const { return streamLoader.numStreams(); }
    void setStreamBudgetMB (int mb) { streamLoader.budgetBytes = (size_t) mb * 1024 * 1024; }
    bool peaksPending() const { return peakPool.getNumJobs() > 0; }

    static juce::File peakCacheFile (const juce::File& f)
    {
        const auto key = juce::String::toHexString (f.getFullPathName().hashCode64()) + "-" + juce::String::toHexString (f.getSize()) + "-" + juce::String::toHexString (f.getLastModificationTime().toMilliseconds());
        return dataDir().getChildFile ("Peaks").getChildFile (key + ".pk");
    }

    static juce::String audioFileWildcard() { return "*.wav;*.aif;*.aiff;*.mp3;*.flac;*.ogg;*.m4a;*.caf;*.aac"; }

    // ---------- recording ----------
    /** Opens the default input device if no inputs are open yet. macOS asks for microphone access the first time. */
    void enableInputs()
    {
        auto* dev = deviceManager.getCurrentAudioDevice();
        if (dev != nullptr && dev->getActiveInputChannels().countNumberOfSetBits() > 0) return;
        auto setup = deviceManager.getAudioDeviceSetup();
        if (auto* type = deviceManager.getCurrentDeviceTypeObject())
        {
            const auto names = type->getDeviceNames (true);
            if (names.isEmpty()) return;
            if (setup.inputDeviceName.isEmpty()) setup.inputDeviceName = names[juce::jmax (0, type->getDefaultDeviceIndex (true))];
        }
        setup.useDefaultInputChannels = true;
        deviceManager.setAudioDeviceSetup (setup, true);
    }
    int numInputs() const
    {
        if (auto* dev = deviceManager.getCurrentAudioDevice()) return dev->getActiveInputChannels().countNumberOfSetBits();
        return 0;
    }

    /** One file to record: the track it belongs to and which device input feeds it (-1 = inputs 1+2 as a stereo pair). */
    struct RecTarget { int trackId = 0; int input = -1; juce::File file; };

    /** Starts writing several inputs to separate WAV files at once; samples are taken only while the transport is playing. */
    bool startRecording (const std::vector<RecTarget>& targets)
    {
        stopRecording();
        std::vector<std::unique_ptr<Rec>> made;
        for (auto& t : targets)
        {
            t.file.getParentDirectory().createDirectory();
            t.file.deleteFile();
            std::unique_ptr<juce::OutputStream> stream (t.file.createOutputStream());
            if (stream == nullptr) return false;
            const int ch = t.input < 0 ? 2 : 1;
            juce::WavAudioFormat wav;
            auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sampleRate).withNumChannels (ch).withBitsPerSample (24));
            if (w == nullptr) return false;
            auto r = std::make_unique<Rec>();
            r->target = t; r->channels = ch;
            r->writer = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (w.release(), recThread, 65536);
            made.push_back (std::move (r));
        }
        const juce::SpinLock::ScopedLockType sl (recLock);
        recs.swap (made);
        return true;
    }
    void stopRecording()
    {
        std::vector<std::unique_ptr<Rec>> old;
        {
            const juce::SpinLock::ScopedLockType sl (recLock);
            old.swap (recs);
        }
        old.clear();      // flushes to disk
    }
    bool isRecordingAudio() const { const juce::SpinLock::ScopedLockType sl (recLock); return ! recs.empty(); }
    /** Level (peak) coming into a recording track's input while recording. */
    float recPeakFor (int trackId) const
    {
        const juce::SpinLock::ScopedLockType sl (recLock);
        for (auto& r : recs) if (r->target.trackId == trackId) return r->peak.load();
        return 0;
    }
    /** Level of a device input channel (always measured while inputs are open). */
    /** The most recent n (up to 16384) samples of input 1. */
    void copyTunerInput (float* dst, int n) const
    {
        n = juce::jmin (n, (int) tunerRing.size());
        const unsigned end = tunerPos.load (std::memory_order_acquire);
        for (int i = 0; i < n; ++i) dst[i] = tunerRing[(end - (unsigned) n + (unsigned) i) & (tunerRing.size() - 1)];
    }
    std::array<float, 16384> tunerRing {}; std::atomic<unsigned> tunerPos { 0 };
    float inputPeak (int channel) const { return channel >= 0 && channel < 8 ? inPeaks[channel].load() : 0.0f; }
    /** How late recorded audio arrives compared with what was heard, in seconds. */
    double recordLatency() const
    {
        if (auto* dev = deviceManager.getCurrentAudioDevice())
            return (dev->getInputLatencyInSamples() + dev->getOutputLatencyInSamples()) / juce::jmax (1.0, sampleRate);
        return 0;
    }

    // ---------- bounce (offline render) ----------
    /** Message thread: take the engine off the audio device and get ready to render (at another sample rate if wanted). */
    void beginOffline (double rate = 0)
    {
        offlineRate = rate > 0 ? rate : sampleRate;
        savedCycle = transport.cycleOn.load(); savedMetro = transport.metronome.load();
        transport.playing = false;
        deviceManager.removeAudioCallback (this);
        transport.sendExternal = false;
        streamsSynchronous = true; streamLoader.setSynchronous (true);      // missing blocks are loaded on the spot, so a render never has gaps
        prepareAll (offlineRate, 512, true);
    }
    /** Any thread, between beginOffline and endOffline: writes a 32-bit float WAV. progress gets 0..1 and returns false to cancel. */
    bool renderOffline (const juce::File& f, double startBeat, double endBeat, double tailSeconds, const std::function<bool (double)>& progress)
    {
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (f.createOutputStream());
        if (stream == nullptr) return false;
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (offlineRate).withNumChannels (2).withBitsPerSample (32)
                                                                                   .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        if (writer == nullptr) return false;
        transport.cycleOn = false; transport.metronome = false;
        transport.pendingLocate = startBeat; transport.playing = true;
        const int bs = 512;
        juce::AudioBuffer<float> buf (2, bs);
        const auto tmap = transport.currentMap();
        const juce::int64 music = (juce::int64) ((tmap->secondsAtBeat (endBeat) - tmap->secondsAtBeat (startBeat)) * offlineRate), total = music + (juce::int64) (tailSeconds * offlineRate);
        bool ok = true;
        for (juce::int64 done = 0; done < total; done += bs)
        {
            if (done >= music) transport.playing = false;
            transport.prepareBlock (bs, offlineRate);
            transport.numInChans = 0;
            applyParamAutomation();
            float* chans[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            renderBlock (chans, 2, bs);
            buf.applyGain (masterGain.load());
            if (! writer->writeFromAudioSampleBuffer (buf, 0, (int) juce::jmin ((juce::int64) bs, total - done))) { ok = false; break; }
            if ((done / bs) % 64 == 0 && progress && ! progress ((double) done / (double) total)) { ok = false; break; }
        }
        transport.playing = false;
        writer.reset();
        if (! ok) f.deleteFile();
        return ok;
    }
    void endOffline()
    {
        transport.cycleOn = savedCycle; transport.metronome = savedMetro;
        transport.playing = false;
        transport.sendExternal = true;
        streamsSynchronous = false; streamLoader.setSynchronous (false);
        prepareAll (sampleRate, juce::jmax (64, blockSize), false);
        deviceManager.addAudioCallback (this);
    }

    /** Writes an audio file in another format: 0 WAV, 1 AIFF, 2 FLAC. Normalising brings the loudest peak to -0.1 dB. */
    bool convertAudio (const juce::File& src, const juce::File& dest, int format, int bits, bool normalise, double targetLufs = 1000.0, double ceilingDb = -1.0, bool dither = false, LoudnessMeter::Result* measured = nullptr, const juce::String* bwfDescription = nullptr, double bwfStartSec = 0.0)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (audioFormats.createReaderFor (src));
        if (reader == nullptr) return false;
        float gain = 1.0f;
        if (targetLufs < 500.0 || measured != nullptr)
        {
            LoudnessMeter m; m.prepare (reader->sampleRate);
            juce::AudioBuffer<float> b (2, 8192);
            for (juce::int64 pos = 0; pos < reader->lengthInSamples; pos += 8192)
            {
                const int n = (int) juce::jmin ((juce::int64) 8192, reader->lengthInSamples - pos);
                reader->read (&b, 0, n, pos, true, true);
                const float* p[2] = { b.getReadPointer (0), b.getReadPointer (1) };
                m.process (p, 2, n);
            }
            auto r = m.result();
            if (targetLufs < 500.0 && r.integrated > -69.0)
            {
                double g = targetLufs - r.integrated;
                if (r.truePeakDb + g > ceilingDb) g = ceilingDb - r.truePeakDb;      // never trade the ceiling for loudness
                gain = (float) juce::Decibels::decibelsToGain (g);
                r.integrated += g; r.truePeakDb += g; r.samplePeakDb += g; r.momentaryMax += g; r.shortTermMax += g;
            }
            if (measured != nullptr) *measured = r;
        }
        if (normalise)
        {
            float a = 0, b = 0, c = 0, d = 0;
            reader->readMaxLevels (0, reader->lengthInSamples, a, b, c, d);
            const float peak = juce::jmax (std::abs (a), std::abs (b), std::abs (c), std::abs (d));
            if (peak > 1.0e-5f) gain = 0.9886f / peak;
        }
        dest.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (dest.createOutputStream());
        if (stream == nullptr) return false;
        juce::WavAudioFormat wav; juce::AiffAudioFormat aiff; juce::FlacAudioFormat flac;
        juce::AudioFormat* fmt = format == 1 ? (juce::AudioFormat*) &aiff : (format == 2 ? (juce::AudioFormat*) &flac : (juce::AudioFormat*) &wav);
        if (format != 0 && bits > 24) bits = 24;
        auto opts = juce::AudioFormatWriterOptions().withSampleRate (reader->sampleRate).withNumChannels (2).withBitsPerSample (bits);
        if (format == 0 && bits == 32) opts = opts.withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
        if (bwfDescription != nullptr && format == 0)       // Broadcast WAV: description, originator, date/time and the position of the first sample in the edit
        {
            const auto meta = juce::WavAudioFormat::createBWAVMetadata (bwfDescription->substring (0, 256), "Overdub Studio", "", juce::Time::getCurrentTime(),
                                                                       (juce::int64) std::llround (bwfStartSec * reader->sampleRate), "A=PCM,F=" + juce::String ((int) reader->sampleRate) + ",W=" + juce::String (bits) + ",M=stereo,T=Overdub Studio");
            std::unordered_map<juce::String, juce::String> m;
            for (auto& k : meta.getAllKeys()) m[k] = meta[k];
            opts = opts.withMetadataValues (m);
        }
        auto writer = fmt->createWriterFor (stream, opts);
        if (writer == nullptr) return false;
        juce::AudioBuffer<float> buf (2, 8192);
        for (juce::int64 pos = 0; pos < reader->lengthInSamples; pos += 8192)
        {
            const int n = (int) juce::jmin ((juce::int64) 8192, reader->lengthInSamples - pos);
            reader->read (&buf, 0, n, pos, true, true);
            if (gain != 1.0f) buf.applyGain (0, n, gain);
            if (dither && bits < 32 && format != 2 + 100)
            {
                const float lsb = 1.0f / (float) (1 << (bits - 1));
                for (int c = 0; c < 2; ++c) { float* d = buf.getWritePointer (c); for (int i = 0; i < n; ++i) d[i] += lsb * (rng.nextFloat() - rng.nextFloat()); }
            }
            if (bits < 32)        // fixed-point files cannot hold anything over full scale
                for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::clip (buf.getWritePointer (c), buf.getReadPointer (c), -1.0f, 1.0f, n);
            if (! writer->writeFromAudioSampleBuffer (buf, 0, n)) return false;
        }
        return true;
    }

    /** For tests: renders `blocks` blocks of the current plan as fast as possible and returns the seconds it took. Call between beginOffline and endOffline. */
    double timeRender (int blocks)
    {
        juce::AudioBuffer<float> buf (2, 512);
        float* chans[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
        transport.cycleOn = false; transport.pendingLocate = 0.0; transport.playing = true;
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < blocks; ++i) { transport.prepareBlock (512, offlineRate); renderBlock (chans, 2, 512); }
        transport.playing = false;
        return (juce::Time::getMillisecondCounterHiRes() - t0) * 0.001;
    }

private:
    // ---------- what a channel is made of ----------
    static constexpr int capacity = 8192, delaySize = 32768, maxSends = 16;

    /** Working memory for one channel; it outlives plan rebuilds so audio carries on smoothly. */
    struct Scratch
    {
        explicit Scratch (int wideChannels = 2) : wide (wideChannels, capacity)
        {
            buf.clear(); wide.clear(); delay.clear(); pre0.clear(); pre1.clear();       // never leave memory unwritten: the side-chain reads the previous block's copy
            midi.ensureSize (8192); noMidi.ensureSize (512);
        }
        juce::AudioBuffer<float> buf { 2, capacity }, wide, delay { 2, delaySize };
        juce::MidiBuffer midi, noMidi;
        juce::AudioBuffer<float> pre0 { 2, capacity }, pre1 { 2, capacity };   // the signal before the fader, one block old and current (swapped every block)
        int w = 0;                                                             // which of the two the channel writes this block
        juce::AudioBuffer<float>& pre (int i) { return i != 0 ? pre1 : pre0; }
        int delayPos = 0;
        float lastSend[maxSends] = {};
    };
    struct Fx { std::shared_ptr<juce::AudioProcessor> p; std::shared_ptr<std::atomic<bool>> bypass; std::shared_ptr<std::atomic<int>> sc = std::make_shared<std::atomic<int>> (0); };
    struct Chain
    {
        int id = 0, kind = Track::Instrument, output = 0;
        bool instSerial = false;      // the instrument must not run at the same moment as other copies of itself
        std::shared_ptr<TrackSource> source;
        std::shared_ptr<AudioTrackSource> audio;
        std::shared_ptr<juce::AudioProcessor> inst;
        std::vector<Fx> fx;
        std::shared_ptr<TrackStrip> strip;
        std::map<int, std::shared_ptr<std::atomic<float>>> sends;      // by bus track id
        std::map<int, std::shared_ptr<std::atomic<bool>>> sendPre;     // true: the send is taken before the fader
        std::shared_ptr<Scratch> scratch;
    };
    /** A frozen copy of the routing that the audio thread renders from. */
    struct PlanChain
    {
        Chain c;
        int dest = -1;                              // index into RenderPlan::buses
        struct SendRef { int bus; std::shared_ptr<std::atomic<float>> level; std::shared_ptr<std::atomic<bool>> pre; };
        std::vector<SendRef> sends;
        bool wantPre = false;                       // something reads this channel's signal before its fader (a pre-fader send or a side-chain)
        std::vector<std::shared_ptr<Scratch>> fxSc; // per effect: the channel that drives its side-chain input, or null
        int delay = 0;                              // samples of latency compensation
    };
    struct RenderPlan { std::vector<PlanChain> leaves, buses; };    // buses in mixing order, main output last

    std::map<int, Chain> tracks;
    struct Retired { std::shared_ptr<RenderPlan> plan; juce::uint64 epoch; };
    std::shared_ptr<RenderPlan> plan;                 // owned by the message thread
    std::atomic<RenderPlan*> livePlan { nullptr };    // what the audio thread renders from
    std::atomic<juce::uint64> audioBlocks { 0 };
    std::vector<Retired> retiredPlans;
    EnginePlayHead playHead;
    juce::OwnedArray<PluginWindow> windows;
    double sampleRate = 48000, prepRate = 48000;
    int blockSize = 256, prepBlock = 256;
    bool attached = false, offline = false;
    OutOfProcessScanner* scannerIpc = nullptr;
    juce::CriticalSection statusLock;
    juce::String status;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    std::atomic<bool> paramsDirty { false };
    juce::SpinLock paramLock;
    std::shared_ptr<const std::vector<ParamLane>> paramLanes;
    std::vector<std::shared_ptr<const std::vector<ParamLane>>> retiredLanes;
    bool savedCycle = false, savedMetro = false;
public:
    juce::AudioFormatManager audioFormats;
private:
    StreamLoader streamLoader;                         // declared before the cache: streams unregister from it when the cache is destroyed
    std::map<juce::String, std::shared_ptr<const AudioData>> audioCache;
    std::map<juce::String, juce::int64> audioStamp;       // size and modification time when each cached file was read
    bool streamsSynchronous = false;

    /** Computes the waveform overview of a streamed file in the background (and keeps it in a cache file). */
    struct PeakJob : juce::ThreadPoolJob
    {
        PeakJob (std::shared_ptr<AudioData> dd, juce::File f, juce::File c, juce::AudioFormatManager& fm)
            : juce::ThreadPoolJob ("peaks"), d (std::move (dd)), file (std::move (f)), cache (std::move (c)), formats (fm) {}
        JobStatus runJob() override
        {
            const size_t count = d->peaks.size();
            std::vector<float> pk (count, 0.0f);
            bool ok = false;
            if (cache.existsAsFile())
            {
                juce::FileInputStream in (cache);
                if (in.openedOk() && in.getTotalLength() == (juce::int64) (count * sizeof (float)))
                    ok = in.read (pk.data(), (int) (count * sizeof (float))) == (int) (count * sizeof (float));
            }
            if (! ok)
            {
                std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (file));
                if (r == nullptr) return jobHasFinished;
                const int chunk = 65536, chs = juce::jlimit (1, 2, (int) r->numChannels);
                juce::AudioBuffer<float> tmp (chs, chunk);
                for (juce::int64 pos = 0; pos < d->length; pos += chunk)
                {
                    if (shouldExit()) return jobHasFinished;
                    const int n = (int) juce::jmin<juce::int64> (chunk, d->length - pos);
                    float* chans[2] = { tmp.getWritePointer (0), chs > 1 ? tmp.getWritePointer (1) : nullptr };
                    r->read (chans, chs, pos, n);
                    for (int c = 0; c < chs; ++c)
                        for (int i = 0; i < n; ++i) { auto& v = pk[(size_t) ((pos + i) / AudioData::peakStep)]; v = juce::jmax (v, std::abs (chans[c][i])); }
                }
                cache.getParentDirectory().createDirectory();
                juce::FileOutputStream out (cache);
                if (out.openedOk()) { out.setPosition (0); out.truncate(); out.write (pk.data(), count * sizeof (float)); }
            }
            d->peaks = std::move (pk);
            d->peaksReady.store (true, std::memory_order_release);
            return jobHasFinished;
        }
        std::shared_ptr<AudioData> d; juce::File file, cache; juce::AudioFormatManager& formats;
    };
    std::map<int, juce::String> appliedBank;
    LoudnessMeter liveMeter;
    MidiOutRouter midiRouter;
    juce::Random rng;
    std::atomic<int> clockSlot { -1 };                       // written by the message thread, read by the audio thread
    std::atomic<bool> sendClockPulses { true }, sendMtc { false };
    bool clockWasPlaying = false;
    double nextClockBeat = 0;
    juce::ThreadPool peakPool { 1 };
    juce::ThreadPool stretchPool { 1 };
    mutable juce::CriticalSection stretchLock;
    std::map<juce::String, std::shared_ptr<const AudioData>> stretchCache;
    std::set<juce::String> stretchPending;
    juce::TimeSliceThread recThread { "Audio recording" };
    struct Rec
    {
        RecTarget target; int channels = 2;
        std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer;
        std::atomic<float> peak { 0 };
    };
    std::vector<std::unique_ptr<Rec>> recs;
    mutable juce::SpinLock recLock;
    std::atomic<float> inPeaks[8];
    std::vector<float> silence = std::vector<float> (16384, 0.0f);
    juce::AudioBuffer<float> mixOut { 2, capacity };
    double clickPhase = 0, clickFreq = 0; int clickLeft = 0;

    bool isBus (int id) const { auto it = tracks.find (id); return it != tracks.end() && it->second.kind == Track::Bus; }

    void prepare (juce::AudioProcessor& p)
    {
        CrashGuard::add (&p, p.getName());
        p.setPlayHead (&playHead);
        p.setNonRealtime (offline);
        p.setRateAndBufferSizeDetails (prepRate, prepBlock);
        p.prepareToPlay (prepRate, prepBlock);
    }

    /** Message thread, with the audio callback detached: readies every processor for a rate and block size. */
    void prepareAll (double rate, int block, bool nonRealtime)
    {
        prepRate = rate; prepBlock = block; offline = nonRealtime; playHead.rate = rate;
        for (auto& kv : tracks)
        {
            auto& c = kv.second;
            std::vector<juce::AudioProcessor*> all { c.source.get(), c.audio.get(), c.inst.get(), c.strip.get() };
            for (auto& f : c.fx) all.push_back (f.p.get());
            for (auto* p : all)
                if (p != nullptr) { p->releaseResources(); prepare (*p); }
        }
        rebuildPlan();
    }

    std::shared_ptr<juce::AudioProcessor> makeDefaultInstrument()
    {
       #if JUCE_MAC
        // The system's General MIDI sound module, a standard Audio Unit on every Mac.
        juce::PluginDescription d;
        d.pluginFormatName = "AudioUnit";
        d.fileOrIdentifier = "AudioUnit:Synths/aumu,dls ,appl";
        d.isInstrument = true;
        juce::String err;
        if (auto inst = formats.createPluginInstance (d, prepRate, prepBlock, err))
            return std::shared_ptr<juce::AudioProcessor> (inst.release());
       #endif
        return std::make_shared<BasicSynth>();
    }


    void loadSlot (const PluginSlot& slot, std::function<void (std::unique_ptr<juce::AudioProcessor>)> done)
    {
        if (slot.descXml.startsWith (Builtin::prefix))
        {
            auto p = Builtin::create (slot.descXml.substring ((int) std::strlen (Builtin::prefix)));
            restoreState (p.get(), slot.state);
            done (std::move (p));
            return;
        }
        juce::PluginDescription d;
        auto xml = juce::parseXML (slot.descXml);
        if (xml == nullptr || ! d.loadFromXml (*xml)) { done (nullptr); return; }
        const auto state = slot.state;
        guardedCreate (d,
            [state, done] (std::unique_ptr<juce::AudioPluginInstance> inst, const juce::String&)
            {
                restoreState (inst.get(), state);
                done (std::move (inst));
            });
    }

    void appendEffect (int id, std::unique_ptr<juce::AudioProcessor> p)
    {
        std::shared_ptr<juce::AudioProcessor> sp (p.release());
        prepare (*sp);
        tracks[id].fx.push_back ({ sp, std::make_shared<std::atomic<bool>> (false) });
        rebuildPlan();
    }
    void setInstrument (int id, std::shared_ptr<juce::AudioProcessor> p, bool serial = false)
    {
        clearParamAutomation();
        auto& c = tracks[id];
        closeWindowsFor (c.inst.get());
        prepare (*p);
        c.inst = std::move (p); c.instSerial = serial;
        if (c.source != nullptr) c.source->setProgram (-1, false);   // force the program to be re-sent
        rebuildPlan();
    }

    void closeWindowsFor (juce::AudioProcessor* p)
    {
        if (p == nullptr) return;
        for (int i = windows.size(); --i >= 0;)
            if (&windows[i]->processor == p) windows.remove (i);
    }

    static int widthOf (juce::AudioProcessor* p) { return p == nullptr ? 2 : juce::jmax (2, p->getTotalNumInputChannels(), p->getTotalNumOutputChannels()); }

    /** Message thread: turns `tracks` into a new plan and hands it to the audio thread. */
    void rebuildPlan()
    {
        // plans the audio thread has finished with can go now, and their plug-ins with them (never on the audio thread)
        const auto done = audioBlocks.load();
        retiredPlans.erase (std::remove_if (retiredPlans.begin(), retiredPlans.end(), [&] (const Retired& r) { return ! attached || done >= r.epoch + 2; }), retiredPlans.end());

        auto next = std::make_shared<RenderPlan>();
        // buses in mixing order: the further a bus is from the main output, the earlier it is mixed
        std::vector<std::pair<int, int>> order;      // depth, id
        for (auto& kv : tracks)
        {
            if (kv.second.kind != Track::Bus) continue;
            int depth = 0, hop = kv.first;
            while (hop != masterId && depth < 64) { auto it = tracks.find (hop); hop = it != tracks.end() && it->second.output != 0 && isBus (it->second.output) ? it->second.output : masterId; ++depth; }
            order.push_back ({ depth, kv.first });
        }
        std::sort (order.begin(), order.end(), [] (const std::pair<int, int>& a, const std::pair<int, int>& b) { return a.first != b.first ? a.first > b.first : a.second > b.second; });
        std::map<int, int> busIndex;
        for (auto& o : order) { busIndex[o.second] = (int) next->buses.size(); PlanChain pc; pc.c = tracks[o.second]; next->buses.push_back (std::move (pc)); }
        const int masterIndex = busIndex.count (masterId) ? busIndex[masterId] : -1;
        auto destOf = [&] (const Chain& c) { return c.id == masterId ? -1 : (c.output != 0 && busIndex.count (c.output) && c.output != c.id ? busIndex[c.output] : masterIndex); };
        for (auto& b : next->buses) b.dest = destOf (b.c);
        int maxLatency = 0;
        for (auto& kv : tracks)
        {
            if (kv.second.kind == Track::Bus) continue;
            PlanChain pc;
            pc.c = kv.second; pc.dest = destOf (pc.c);
            for (auto& sd : pc.c.sends) if (busIndex.count (sd.first)) pc.sends.push_back ({ busIndex[sd.first], sd.second, pc.c.sendPre.count (sd.first) ? pc.c.sendPre[sd.first] : nullptr });
            int latency = pc.c.inst != nullptr ? pc.c.inst->getLatencySamples() : 0;
            for (auto& f : pc.c.fx) if (! f.bypass->load()) latency += f.p->getLatencySamples();
            pc.delay = latency;                       // turned into "how much to hold this track back" below
            maxLatency = juce::jmax (maxLatency, latency);
            next->leaves.push_back (std::move (pc));
        }
        maxLatency = juce::jmin (maxLatency, delaySize - capacity - 1);
        // the working memory may still be in use by the plan being replaced, so it is never resized: a channel that needs
        // more room (a plug-in with many outputs was added) gets a fresh one instead
        auto size = [this] (PlanChain& pc)
        {
            int wide = widthOf (pc.c.inst.get());
            for (auto& f : pc.c.fx) wide = juce::jmax (wide, widthOf (f.p.get()));
            if (pc.c.scratch->wide.getNumChannels() < wide)
            {
                pc.c.scratch = std::make_shared<Scratch> (wide);
                tracks[pc.c.id].scratch = pc.c.scratch;
            }
            if (pc.sends.size() > (size_t) maxSends) pc.sends.resize ((size_t) maxSends);
        };
        for (auto& l : next->leaves) { l.delay = juce::jlimit (0, delaySize - capacity - 1, maxLatency - l.delay); size (l); }
        for (auto& b : next->buses) { b.delay = 0; size (b); }
        {   // who reads whom before the fader
            std::map<int, PlanChain*> byId;
            for (auto& l : next->leaves) byId[l.c.id] = &l;
            for (auto& b : next->buses) byId[b.c.id] = &b;
            auto link = [&byId, this] (PlanChain& pc)
            {
                pc.fxSc.assign (pc.c.fx.size(), nullptr);
                for (size_t i = 0; i < pc.c.fx.size(); ++i)
                {
                    const int src = pc.c.fx[i].sc->load();
                    auto it = byId.find (src);
                    if (src > 0 && src != pc.c.id && it != byId.end()) { it->second->wantPre = true; pc.fxSc[i] = it->second->c.scratch; }
                }
                for (auto& sd : pc.sends) if (sd.pre != nullptr && sd.pre->load()) pc.wantPre = true;
                if (pc.c.id == listenPreId.load()) pc.wantPre = true;
            };
            for (auto& l : next->leaves) link (l);
            for (auto& b : next->buses) link (b);
        }

        // hand the new plan to the audio thread with one atomic store; the old one is kept until the audio thread has moved on
        auto old = std::move (plan);
        plan = next;
        livePlan.store (next.get(), std::memory_order_release);
        if (old != nullptr) retiredPlans.push_back ({ std::move (old), audioBlocks.load() });
    }

    // ---------- rendering (audio thread and its helpers) ----------
    /** Runs one processor on a stereo buffer, whatever channel layout the processor has. */
    static void run (juce::AudioProcessor& p, juce::AudioBuffer<float>& stereo, juce::MidiBuffer& midi, Scratch& s, int n, const juce::AudioBuffer<float>* side = nullptr)
    {
        CrashGuard::processing.store (&p, std::memory_order_relaxed);
        if (p.isSuspended()) return;
        const int ins = p.getTotalNumInputChannels(), outs = p.getTotalNumOutputChannels();
        const int chs = juce::jmax (ins, outs);
        const juce::ScopedLock lock (p.getCallbackLock());
        if (chs == 2 && ins != 1) { p.processBlock (stereo, midi); return; }
        if (chs < 1 || chs > s.wide.getNumChannels()) return;
        juce::AudioBuffer<float> wide (s.wide.getArrayOfWritePointers(), chs, n);
        wide.clear();
        if (ins == 1) { wide.addFrom (0, 0, stereo, 0, 0, n, 0.5f); wide.addFrom (0, 0, stereo, 1, 0, n, 0.5f); }
        else for (int c = 0; c < juce::jmin (2, ins); ++c) wide.copyFrom (c, 0, stereo, c, 0, n);
        if (side != nullptr && ins >= 4) for (int c = 0; c < 2; ++c) wide.copyFrom (2 + c, 0, side->getReadPointer (c), n);     // the side-chain input
        p.processBlock (wide, midi);
        if (outs >= 2) { stereo.copyFrom (0, 0, wide, 0, 0, n); stereo.copyFrom (1, 0, wide, 1, 0, n); }
        else if (outs == 1) { stereo.copyFrom (0, 0, wide, 0, 0, n); stereo.copyFrom (1, 0, wide, 0, 0, n); }
    }

    /** The first half of a track's chain: its notes or audio, and its instrument. */
    void generate (PlanChain& pc, int n)
    {
        const juce::ScopedNoDenormals noDenormals;
        auto& c = pc.c;
        auto& s = *c.scratch;
        juce::AudioBuffer<float> buf (s.buf.getArrayOfWritePointers(), 2, n);
        s.midi.clear();
        buf.clear();
        if (c.source != nullptr) c.source->processBlock (buf, s.midi);
        if (c.audio != nullptr) c.audio->processBlock (buf, s.midi);
        if (c.inst != nullptr) run (*c.inst, buf, s.midi, s, n);
    }

    /** Renders one channel into its own buffer. Safe to call for different channels on different threads at once. */
    void renderChain (PlanChain& pc, int n)
    {
        const juce::ScopedNoDenormals noDenormals;
        auto& c = pc.c;
        auto& s = *c.scratch;
        juce::AudioBuffer<float> buf (s.buf.getArrayOfWritePointers(), 2, n);
        if (c.kind != Track::Bus && ! c.instSerial) generate (pc, n);
        for (size_t fi = 0; fi < c.fx.size(); ++fi)
        {
            auto& f = c.fx[fi];
            if (f.bypass->load (std::memory_order_relaxed)) continue;
            s.noMidi.clear();
            const Scratch* sc = fi < pc.fxSc.size() ? pc.fxSc[fi].get() : nullptr;
            const juce::AudioBuffer<float>* side = sc != nullptr ? &const_cast<Scratch*> (sc)->pre (1 - sc->w) : nullptr;   // what that channel played one block ago
            if (auto* bf = dynamic_cast<BuiltinFx*> (f.p.get()))
            {
                if (side != nullptr && bf->useSidechain()) { bf->scL = side->getReadPointer (0); bf->scR = side->getReadPointer (1); }
                run (*f.p, buf, s.noMidi, s, n);
                bf->scL = bf->scR = nullptr;
            }
            else run (*f.p, buf, s.noMidi, s, n, side);
        }
        if (pc.wantPre) for (int ch = 0; ch < 2; ++ch) juce::FloatVectorOperations::copy (s.pre (s.w).getWritePointer (ch), buf.getReadPointer (ch), n);
        c.strip->processBlock (buf, s.noMidi);
        if (pc.delay > 0)     // hold this track back so it lines up with slower ones
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                float* line = s.delay.getWritePointer (ch);
                float* d = buf.getWritePointer (ch);
                int w = s.delayPos;
                for (int i = 0; i < n; ++i)
                {
                    line[w] = d[i];
                    d[i] = line[(w - pc.delay + delaySize) & (delaySize - 1)];
                    w = (w + 1) & (delaySize - 1);
                }
            }
            s.delayPos = (s.delayPos + n) & (delaySize - 1);
        }
    }

    /** The helpers that render track chains alongside the audio thread. */
    class Pool
    {
    public:
        Pool (Engine& e, int count) : engine (e)
        {
            for (int i = 0; i < count; ++i) workers.add (new Worker (*this, i));
        }
        ~Pool()
        {
            for (auto* w : workers) { w->signalThreadShouldExit(); w->wake.signal(); }
            for (auto* w : workers) w->stopThread (2000);
        }
        int size() const { return workers.size(); }

        void render (RenderPlan& p, int n)
        {
            const int jobs = (int) p.leaves.size();
            const int helpers = juce::jmin (workers.size(), jobs - 1);
            current = &p; samples = n; count = jobs;
            next.store (0); pending.store (jobs); finished.store (0); done.reset();
            for (int i = 0; i < helpers; ++i) workers[i]->wake.signal();
            work();
            // every helper that was woken must report back before the plan can change under it
            int spins = 0;
            while (pending.load (std::memory_order_acquire) > 0 || finished.load (std::memory_order_acquire) < helpers)
            {
                if (++spins < 400) continue;                    // short busy wait: helpers usually finish within microseconds
                done.wait (1);                                  // then sleep until a helper reports in (never spin on a busy machine)
            }
        }

    private:
        struct Worker : juce::Thread
        {
            Worker (Pool& p, int index) : juce::Thread ("Overdub render " + juce::String (index + 1)), pool (p)
            {
                const auto opts = juce::Thread::RealtimeOptions().withPriority (9).withApproximateAudioProcessingTime (juce::jmax (64, p.engine.blockSize), juce::jmax (8000.0, p.engine.sampleRate));
                if (! startRealtimeThread (opts)) startThread (juce::Thread::Priority::highest);
            }
            void run() override
            {
                juce::WorkgroupToken token;
                pool.engine.deviceManager.getDeviceAudioWorkgroup().join (token);     // share the audio device's deadline where the system supports it
                while (! threadShouldExit())
                {
                    wake.wait (-1);
                    if (threadShouldExit()) break;
                    pool.work();
                    pool.finished.fetch_add (1, std::memory_order_release);
                    pool.done.signal();
                }
            }
            Pool& pool;
            juce::WaitableEvent wake;
        };

        void work()
        {
            for (;;)
            {
                const int i = next.fetch_add (1, std::memory_order_acq_rel);
                if (i >= count) break;
                engine.renderChain (current->leaves[(size_t) i], samples);
                pending.fetch_sub (1, std::memory_order_release);
            }
        }

        Engine& engine;
        juce::OwnedArray<Worker> workers;
        RenderPlan* current = nullptr;
        int samples = 0, count = 0;
        std::atomic<int> next { 0 }, pending { 0 }, finished { 0 };
        juce::WaitableEvent done { true };
    };
    std::unique_ptr<Pool> pool;

    /** Renders n samples (n <= capacity) of the whole mix into out[0..1], before the master fader. */
    void renderBlock (float* const* out, int numOut, int n)
    {
        for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) juce::FloatVectorOperations::clear (out[c], n);
        RenderPlan* p = livePlan.load (std::memory_order_acquire);
        struct Tick { std::atomic<juce::uint64>& c; ~Tick() { c.fetch_add (1, std::memory_order_release); } } tick { audioBlocks };
        if (p == nullptr || n > capacity) return;

        // 1. every track, side by side. The system's General MIDI synth cannot run several copies at the same
        //    moment, so tracks using it have their instrument played here first; their effects still run in parallel.
        for (auto& l : p->leaves) if (l.c.instSerial) generate (l, n);
        if (pool != nullptr && p->leaves.size() > 1) pool->render (*p, n);
        else for (auto& l : p->leaves) renderChain (l, n);

        // 2. sum tracks into the buses they feed, then mix the buses in order
        for (auto& b : p->buses) for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::clear (b.c.scratch->buf.getWritePointer (c), n);
        auto feed = [&] (PlanChain& from)
        {
            auto& src = from.c.scratch->buf;
            if (from.dest >= 0)
                for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::add (p->buses[(size_t) from.dest].c.scratch->buf.getWritePointer (c), src.getReadPointer (c), n);
            float* last = from.c.scratch->lastSend;
            for (size_t k = 0; k < from.sends.size() && k < (size_t) maxSends; ++k)
            {
                const bool pre = from.sends[k].pre != nullptr && from.sends[k].pre->load (std::memory_order_relaxed);
                float g = from.sends[k].level->load (std::memory_order_relaxed);
                if (pre && from.c.strip->muted.load (std::memory_order_relaxed)) g = 0;        // a muted channel sends nothing, before or after its fader
                auto& dst = p->buses[(size_t) from.sends[k].bus].c.scratch->buf;
                const auto& sig = pre ? from.c.scratch->pre (from.c.scratch->w) : src;
                for (int c = 0; c < 2; ++c) dst.addFromWithRamp (c, 0, sig.getReadPointer (c), n, last[k], g);
                last[k] = g;
            }
        };
        for (auto& l : p->leaves) feed (l);
        for (auto& b : p->buses) { renderChain (b, n); feed (b); }
        for (auto& l : p->leaves) if (l.wantPre) l.c.scratch->w ^= 1;      // this block's pre-fader signal becomes the one-block-old one
        for (auto& b : p->buses) if (b.wantPre) b.c.scratch->w ^= 1;

        // 3. the main output is the last bus
        if (! p->buses.empty())
        {
            auto& m = p->buses.back().c.scratch->buf;
            for (int c = 0; c < juce::jmin (2, numOut); ++c) if (out[c] != nullptr) juce::FloatVectorOperations::copy (out[c], m.getReadPointer (c), n);
            for (int c = 2; c < numOut; ++c) if (out[c] != nullptr) juce::FloatVectorOperations::clear (out[c], n);
        }

        // 4. listening to one channel alone (after its fader, or before it)
        if (const int lt = listenTrack.load(); lt != 0)
        {
            PlanChain* hit = nullptr;
            for (auto& l : p->leaves) if (l.c.id == lt) hit = &l;
            for (auto& b : p->buses) if (b.c.id == lt) hit = &b;
            if (hit != nullptr)
            {
                const bool pre = listenPreId.load() == lt;
                const auto& sig = pre ? hit->c.scratch->pre (1 - hit->c.scratch->w) : hit->c.scratch->buf;
                for (int c = 0; c < juce::jmin (2, numOut); ++c) if (out[c] != nullptr) juce::FloatVectorOperations::copy (out[c], sig.getReadPointer (c), n);
            }
        }
    }

    void applyParamAutomation()
    {
        std::shared_ptr<const std::vector<ParamLane>> lanes;
        {
            const juce::SpinLock::ScopedTryLockType sl (paramLock);
            if (! sl.isLocked()) return;
            lanes = paramLanes;
        }
        if (lanes == nullptr || lanes->empty()) return;
        const auto& bi = transport.info;
        const double beat = bi.numSegs > 0 ? bi.seg[0].b0 : bi.beat;
        for (auto& l : *lanes)
        {
            const float v = juce::jlimit (0.0f, 1.0f, l.curve->at (beat));
            if (std::abs (l.param->getValue() - v) > 1.0e-4f) { l.param->setValue (v); paramsDirty.store (true, std::memory_order_relaxed); }
        }
    }

    // ---------- audio callback ----------
    void audioDeviceAboutToStart (juce::AudioIODevice* d) override
    {
        sampleRate = d->getCurrentSampleRate(); blockSize = d->getCurrentBufferSizeSamples();
        liveMeter.setLive (true); liveMeter.prepare (sampleRate);
        outputLatencyMs = d->getOutputLatencyInSamples() * 1000.0 / juce::jmax (1.0, sampleRate);
        attached = true;
        prepareAll (sampleRate, juce::jmax (64, blockSize), false);
    }
    void audioDeviceStopped() override { attached = false; }

    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut, int total,
                                           const juce::AudioIODeviceCallbackContext&) override
    {
        // some devices hand over more than they said they would: take it in pieces the plug-ins were prepared for
        for (int offset = 0; offset < total;)
        {
            const int n = juce::jmin (total - offset, prepBlock, capacity);
            float* outs[8] = {};
            const int no = juce::jmin (8, numOut);
            for (int c = 0; c < no; ++c) outs[c] = out[c] != nullptr ? out[c] + offset : nullptr;

            transport.prepareBlock (n, sampleRate);
            const auto& bi = transport.info;
            transport.numInChans = juce::jmin (8, numIn); transport.inSamples = n;
            for (int c = 0; c < transport.numInChans; ++c) transport.inChans[c] = in[c] != nullptr ? in[c] + offset : nullptr;
            applyParamAutomation();
            for (int c = 0; c < 8; ++c)
            {
                float pkc = 0;
                if (c < numIn && in[c] != nullptr) { auto rg = juce::FloatVectorOperations::findMinAndMax (in[c] + offset, n); pkc = juce::jmax (-rg.getStart(), rg.getEnd()); }
                inPeaks[c].store (juce::jmax (pkc, inPeaks[c].load (std::memory_order_relaxed) * 0.93f), std::memory_order_relaxed);
            }
            if (numIn > 0 && in[0] != nullptr)                                          // the last moments of input 1, for the tuner
            {
                unsigned pos = tunerPos.load (std::memory_order_relaxed);
                for (int i = 0; i < n; ++i) tunerRing[(pos + (unsigned) i) & (tunerRing.size() - 1)] = in[0][offset + i];
                tunerPos.store (pos + (unsigned) n, std::memory_order_release);
            }
            if (bi.playing && n <= (int) silence.size())
            {
                const juce::SpinLock::ScopedTryLockType sl (recLock);
                if (sl.isLocked() && ! recs.empty())
                {
                    const double from = recFromBeat.load(), to = recToBeat.load();
                    for (int k = 0; k < bi.numSegs; ++k)             // sample-exact start and end of the recording inside the block
                    {
                        const auto& sg = bi.seg[k];
                        const double a = juce::jmax (from, sg.b0), b = juce::jmin (to, sg.b1);
                        if (b <= a) continue;
                        const int i0 = juce::jlimit (sg.s0, sg.s1, sg.s0 + (int) std::round ((a - sg.b0) * sg.spb));
                        const int i1 = juce::jlimit (sg.s0, sg.s1, sg.s0 + (int) std::round ((b - sg.b0) * sg.spb));
                        if (i1 <= i0) continue;
                        for (auto& r : recs)
                        {
                            const int in0 = r->target.input < 0 ? 0 : r->target.input;
                            const float* l = in0 < numIn && in[in0] != nullptr ? in[in0] + offset + i0 : silence.data();
                            const float* rr = r->target.input < 0 ? (numIn > 1 && in[1] != nullptr ? in[1] + offset + i0 : l) : l;
                            const float* chans[2] = { l, rr };
                            r->writer->write (chans, i1 - i0);
                            auto rg = juce::FloatVectorOperations::findMinAndMax (l, i1 - i0);
                            r->peak.store (juce::jmax (r->peak.load() * 0.93f, -rg.getStart(), rg.getEnd()));
                        }
                    }
                }
            }
            renderBlock (outs, no, n);
            transport.blockDueMs.store (juce::Time::getMillisecondCounterHiRes() + outputLatencyMs, std::memory_order_relaxed);
            if (const int cs = clockSlot.load (std::memory_order_acquire); cs >= 0) sendClock (bi, n, cs, sendClockPulses.load (std::memory_order_relaxed), sendMtc.load (std::memory_order_relaxed));

            if (bi.playing && transport.metronome.load())
                for (int k = 0; k < bi.numSegs; ++k)
                {
                    const auto& sg = bi.seg[k];
                    bi.map->clicks (sg.b0, sg.b1, [&] (double b, bool barStart)
                    {
                        const int pos = juce::jlimit (0, n - 1, sg.s0 + (int) ((b - sg.b0) * sg.spb));
                        renderClick (outs, no, clickStart, pos);                 // finish any click still sounding
                        clickFreq = barStart ? 1760.0 : 1175.0;
                        clickLeft = (int) (sampleRate * 0.03); clickPhase = 0; clickStart = pos;
                    });
                }
            renderClick (outs, no, clickStart, n);
            clickStart = 0;

            if (loudnessResetRequested.exchange (false)) { liveMeter.reset(); lufsM = lufsS = truePeakDb = -200.0f; }
            const float g = masterGain.load();
            float pk = 0;
            for (int c = 0; c < no; ++c)
                if (outs[c] != nullptr)
                {
                    juce::FloatVectorOperations::multiply (outs[c], g, n);
                    auto r = juce::FloatVectorOperations::findMinAndMax (outs[c], n);
                    const float chPeak = juce::jmax (-r.getStart(), r.getEnd());
                    pk = juce::jmax (pk, chPeak);
                    if (c == 0) masterPeakL = juce::jmax (chPeak, masterPeakL.load() * 0.9f);
                    if (c == 1) masterPeakR = juce::jmax (chPeak, masterPeakR.load() * 0.9f);
                }
            masterPeak = juce::jmax (pk, masterPeak.load() * 0.9f);
            if (! offline && no >= 2 && outs[0] != nullptr && outs[1] != nullptr)
            {
                // control room: monitor level, dim, mono, talkback (the first input is mixed in and the programme is turned down while it is open)
                const bool talk = talkback.load();
                float cr = monitorLevel.load() * (monitorDim.load() ? 0.1f : 1.0f) * (talk ? 0.3f : 1.0f);
                for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::multiply (outs[c], cr, n);
                if (talk && numIn > 0 && in[0] != nullptr) for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::addWithMultiply (outs[c], in[0] + offset, 0.8f, n);
                if (monitorMono.load()) for (int i = 0; i < n; ++i) { const float m = 0.5f * (outs[0][i] + outs[1][i]); outs[0][i] = outs[1][i] = m; }
            }
            if (no >= 2 && outs[0] != nullptr && outs[1] != nullptr && ! offline)
            {
                const float* lp[2] = { outs[0], outs[1] };
                liveMeter.process (lp, 2, n);
                lufsM = (float) liveMeter.momentary(); lufsS = (float) liveMeter.shortTerm();
                truePeakDb = juce::Decibels::gainToDecibels (liveMeter.truePeakLinear(), -200.0f);
            }
            offset += n;
        }
    }

    double outputLatencyMs = 0;
    /** MIDI start/continue/stop and 24 clock pulses per quarter note to the clock output. */
    void sendClock (const BlockInfo& bi, int n, int clockSlot, bool sendClockPulses, bool sendMtc)
    {
        const double base = transport.blockDueMs.load (std::memory_order_relaxed), sr = bi.sampleRate;
        if (bi.playing && ! clockWasPlaying)
        {
            const int sixteenths = juce::jmax (0, (int) std::lround (bi.beat * 4.0));
            if (sixteenths == 0) midiRouter.pushRaw (clockSlot, 0xFA, 0, 0, 1, base);
            else { midiRouter.pushRaw (clockSlot, 0xF2, (juce::uint8) (sixteenths & 127), (juce::uint8) ((sixteenths >> 7) & 127), 3, base); midiRouter.pushRaw (clockSlot, 0xFB, 0, 0, 1, base); }
        }
        if (! bi.playing && clockWasPlaying) midiRouter.pushRaw (clockSlot, 0xFC, 0, 0, 1, base);
        clockWasPlaying = bi.playing;
        if (! bi.playing) return;
        if (sendMtc)
            for (int k = 0; k < bi.numSegs; ++k)
            {
                const auto& sg = bi.seg[k];
                const double secEnd = sg.sec0 + (sg.s1 - sg.s0) / sr;
                for (long long q = (long long) std::ceil (sg.sec0 * 120.0 - 1.0e-9); q / 120.0 < secEnd - 1.0e-9; ++q)
                    if (q >= 0) midiRouter.pushRaw (clockSlot, 0xF1, Mtc::quarterFrameData (q), 0, 2, base + (sg.s0 / sr + (q / 120.0 - sg.sec0)) * 1000.0);
            }
        if (! sendClockPulses) return;
        for (int k = 0; k < bi.numSegs; ++k)
        {
            const auto& sg = bi.seg[k];
            for (double b = std::ceil (sg.b0 * 24.0 - 1.0e-9) / 24.0; b < sg.b1 - 1.0e-9; b += 1.0 / 24.0)
                midiRouter.pushRaw (clockSlot, 0xF8, 0, 0, 1, base + (sg.s0 + (b - sg.b0) * sg.spb) * 1000.0 / sr);
        }
        juce::ignoreUnused (n);
    }
    int clickStart = 0;
    void renderClick (float* const* out, int numOut, int from, int to)
    {
        for (int i = from; i < to && clickLeft > 0; ++i, --clickLeft)
        {
            const float env = (float) clickLeft / (float) (sampleRate * 0.03);
            const float s = (float) std::sin (clickPhase) * env * env * 0.35f;
            clickPhase += juce::MathConstants<double>::twoPi * clickFreq / sampleRate;
            for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) out[c][i] += s;
        }
    }

    // ---------- scan thread ----------
    void setStatus (const juce::String& t) { const juce::ScopedLock sl (statusLock); status = t; }

    void run() override
    {
        for (auto* f : formats.getFormats())
        {
            if (threadShouldExit()) break;
            juce::PluginDirectoryScanner scanner (known, *f, f->getDefaultLocationsToSearch(), true,
                                                  dataDir().getChildFile ("scan-crashed-" + f->getName() + ".txt"), true);
            juce::String name;
            for (;;)
            {
                if (threadShouldExit()) break;
                setStatus ("Scanning " + f->getName() + " plug-ins: " + scanner.getNextPluginFileThatWillBeScanned().fromLastOccurrenceOf ("/", false, false));
                if (! scanner.scanNextFile (true, name)) break;
            }
        }
        setStatus ({});
        if (! threadShouldExit()) scanDoneFile().replaceWithText (juce::Time::getCurrentTime().toString (true, true));
        auto flag = alive;
        juce::MessageManager::callAsync ([this, flag]
        {
            if (! flag->load()) return;
            savePluginList();
            if (onPluginListChanged) onPluginListChanged();
        });
    }
};
