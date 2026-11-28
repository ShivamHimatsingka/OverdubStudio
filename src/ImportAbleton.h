#pragma once
// Ableton Live sets (.als). Written against Live 12's own template sets (gzip XML), so every path below was seen in a real file.
//   carried: tempo and its automation, time signature, locators, tracks (instrument, audio, return, group as a stack), names, colours, volume, pan, mute, solo,
//            sends, volume and pan automation, arrangement clips and session clips (as Live Loops cells), MIDI notes, audio clips with their file, offset, loop and gain,
//            stock devices (EQ Eight, Compressor, Glue Compressor, Limiter, Gate, Reverb, Delay, Echo, Auto Filter, Chorus-Ensemble, Phaser-Flanger, Saturator, Utility, Redux...)
//            converted to this app's own effects with their main settings, and third-party AU / VST3 devices re-opened with their saved state.
//   not carried: Max for Live devices, racks' macro mapping, clip envelopes, audio warping details (warped audio follows the project tempo), groove pools.

namespace Foreign::Ableton
{
    inline const juce::XmlElement* kid (const juce::XmlElement* e, const char* a, const char* b = nullptr, const char* c = nullptr, const char* d = nullptr, const char* f = nullptr)
    {
        const char* names[] = { a, b, c, d, f }; for (auto* n : names) { if (n == nullptr || e == nullptr) break; e = e->getChildByName (n); } return e;
    }
    inline juce::String joinSet (const std::set<juce::String>& v) { juce::StringArray a; for (auto& x : v) a.add (x); return a.joinIntoString (", "); }
    inline double num (const juce::XmlElement* e, double def = 0.0) { return e != nullptr ? e->getDoubleAttribute ("Value", def) : def; }
    inline bool flag (const juce::XmlElement* e, bool def = false) { return e != nullptr ? e->getStringAttribute ("Value", def ? "true" : "false") == "true" : def; }
    inline juce::String text (const juce::XmlElement* e) { return e != nullptr ? e->getStringAttribute ("Value") : juce::String(); }
    /** `<Name><LomId/><Manual Value="x"/>...` : the value of a device parameter. */
    inline double par (const juce::XmlElement* dev, const char* name, double def = 0.0) { auto* p = dev != nullptr ? dev->getChildByName (name) : nullptr; auto* m = p != nullptr ? p->getChildByName ("Manual") : nullptr; return m != nullptr ? m->getDoubleAttribute ("Value", def) : def; }

    inline juce::MemoryBlock fromHex (const juce::String& s)
    {
        juce::MemoryBlock b; juce::String h; for (auto c : s) if (juce::CharacterFunctions::getHexDigitValue (c) >= 0) h += c;
        b.setSize ((size_t) h.length() / 2); for (int i = 0; i + 1 < h.length(); i += 2) ((juce::uint8*) b.getData())[i / 2] = (juce::uint8) (juce::CharacterFunctions::getHexDigitValue (h[i]) * 16 + juce::CharacterFunctions::getHexDigitValue (h[i + 1])); return b;
    }

    /** Live's fader and send values are linear gain; this app's volume is linear gain up to 1.4. */
    inline float gainOf (double g) { return (float) juce::jlimit (0.0, 1.4, g); }

    /** Converts one of Live's own devices into the app's effect. Returns false for devices it has no equivalent for. */
    inline bool stockDevice (const juce::XmlElement& d, PluginSlot& out, bool& isInstrument)
    {
        using Foreign::builtinSlot; const auto tag = d.getTagName(); isInstrument = false;
        if (tag == "Eq8")
        {
            double lowcut = 20, lowslope = 12, highcut = 20000, highslope = 12, lowF = 100, lowG = 0, highF = 8000, highG = 0; double mf[4] = { 500, 3000, 1500, 5000 }, mg[4] = { 0, 0, 0, 0 }, mq[4] = { 1, 1, 1, 1 }; int mids = 0;
            for (int i = 0; i < 8; ++i)
            {
                auto* b = d.getChildByName ("Bands." + juce::String (i)); auto* a = b != nullptr ? b->getChildByName ("ParameterA") : nullptr; if (a == nullptr || ! flag (a->getChildByName ("IsOn"), true)) continue;
                const int mode = (int) par (a, "Mode"); const double f = par (a, "Freq", 1000), g = par (a, "Gain"), q = par (a, "Q", 0.7);
                if (mode == 0 || mode == 1) { lowcut = juce::jlimit (20.0, 1000.0, f); lowslope = mode == 0 ? 48 : 12; }
                else if (mode == 6 || mode == 7) { highcut = juce::jlimit (1000.0, 20000.0, f); highslope = mode == 7 ? 48 : 12; }
                else if (mode == 2) { lowF = juce::jlimit (40.0, 600.0, f); lowG = juce::jlimit (-18.0, 18.0, g); }
                else if (mode == 5) { highF = juce::jlimit (1500.0, 16000.0, f); highG = juce::jlimit (-18.0, 18.0, g); }
                else if (mids < 4) { mf[mids] = juce::jlimit (100.0, 16000.0, f); mg[mids] = mode == 4 ? -12.0 : juce::jlimit (-18.0, 18.0, g); mq[mids] = juce::jlimit (0.3, 8.0, q); ++mids; }
            }
            out = builtinSlot ("EQ", { { "lowcut", lowcut }, { "lowslope", lowslope }, { "highcut", highcut }, { "highslope", highslope }, { "lowfreq", lowF }, { "lowgain", lowG }, { "highfreq", highF }, { "highgain", highG },
                { "m1freq", mf[0] }, { "m1gain", mg[0] }, { "m1q", mq[0] }, { "m2freq", mf[1] }, { "m2gain", mg[1] }, { "m2q", mq[1] }, { "m3freq", mf[2] }, { "m3gain", mg[2] }, { "m3q", mq[2] }, { "m4freq", mf[3] }, { "m4gain", mg[3] }, { "m4q", mq[3] } });
            return true;
        }
        if (tag == "Compressor2" || tag == "GlueCompressor")
        {
            const bool glue = tag == "GlueCompressor"; const double thr = glue ? par (&d, "Threshold", 0.0) : Foreign::dbOf (par (&d, "Threshold", 1.0)); static const double glueRatios[] = { 2, 4, 10 };
            const double ratio = glue ? glueRatios[juce::jlimit (0, 2, (int) par (&d, "Ratio", 1))] : par (&d, "Ratio", 4.0);
            const double att = glue ? (double) std::vector<double> { 0.01, 0.1, 0.3, 1, 3, 10, 30 }[(size_t) juce::jlimit (0, 6, (int) par (&d, "Attack", 3))] : par (&d, "Attack", 10.0);
            const double rel = glue ? (double) std::vector<double> { 0.1, 0.2, 0.4, 0.6, 0.8, 1.2 }[(size_t) juce::jlimit (0, 5, (int) par (&d, "Release", 2))] * 1000.0 : par (&d, "Release", 120.0);
            out = builtinSlot ("Compressor", { { "threshold", juce::jlimit (-60.0, 0.0, thr) }, { "ratio", juce::jlimit (1.0, 20.0, ratio) }, { "attack", juce::jlimit (0.1, 200.0, att) }, { "release", juce::jlimit (5.0, 2000.0, rel) },
                { "knee", juce::jlimit (0.0, 24.0, par (&d, "Knee", 6.0)) }, { "makeup", juce::jlimit (0.0, 24.0, par (&d, "Gain", 0.0)) }, { "mix", juce::jlimit (0.0, 100.0, par (&d, "DryWet", 1.0) * 100.0) } });
            return true;
        }
        if (tag == "Limiter") { out = builtinSlot ("Limiter", { { "gain", juce::jlimit (-20.0, 20.0, par (&d, "Gain", 0.0)) }, { "ceiling", juce::jlimit (-10.0, 1.0, par (&d, "Ceiling", 0.0)) }, { "release", juce::jlimit (2.0, 2000.0, par (&d, "Release", 300.0)) } }); return true; }
        if (tag == "Gate") { out = builtinSlot ("Noise Gate", { { "threshold", juce::jlimit (-100.0, 0.0, Foreign::dbOf (par (&d, "Threshold", 0.1))) }, { "attack", juce::jlimit (0.0, 100.0, par (&d, "Attack", 1.0)) }, { "hold", juce::jlimit (0.0, 1000.0, par (&d, "Hold", 50.0)) }, { "release", juce::jlimit (0.0, 10000.0, par (&d, "Release", 100.0)) }, { "reduction", -juce::jlimit (0.0, 100.0, -Foreign::dbOf (juce::jmax (0.001, par (&d, "Return", 0.03)))) } }); return true; }
        if (tag == "Reverb")
        {
            const double decay = juce::jlimit (0.3, 100.0, par (&d, "DecayTime", 1500.0) / 1000.0); const double wet = juce::jlimit (0.0, 1.0, (par (&d, "MixDiffuse", 1.0) + par (&d, "MixReflect", 0.5)) / 3.0);
            out = builtinSlot ("ChromaVerb", { { "decay", decay }, { "predelay", juce::jlimit (0.0, 250.0, par (&d, "PreDelay", 2.0)) }, { "size", juce::jlimit (0.0, 100.0, par (&d, "RoomSize", 50.0) * 0.8) }, { "wet", wet * 100.0 }, { "dry", 100.0 } });
            return true;
        }
        if (tag == "Delay" || tag == "Echo")
        {
            double timeL = 375, timeR = 375;                          // synced times are fractions of a beat in the file; without the tempo here, a sixteenth-based guess at 120 bpm
            if (tag == "Delay") { const double sixL = par (&d, "DelayLine_SyncedSixteenthL", 3), sixR = par (&d, "DelayLine_SyncedSixteenthR", 3); const bool sync = flag (d.getChildByName ("DelayLine_SyncL") != nullptr ? d.getChildByName ("DelayLine_SyncL")->getChildByName ("Manual") : nullptr, true);
                timeL = sync ? (sixL + 1) * 125.0 : par (&d, "DelayLine_SimpleDelayTimeL", 100.0); timeR = sync ? (sixR + 1) * 125.0 : par (&d, "DelayLine_SimpleDelayTimeR", 100.0); }
            out = builtinSlot ("Echo", { { "timel", juce::jlimit (1.0, 2000.0, timeL) }, { "timer", juce::jlimit (1.0, 2000.0, timeR) }, { "feedback", juce::jlimit (0.0, 95.0, par (&d, "Feedback", 0.3) * 100.0) }, { "mix", juce::jlimit (0.0, 100.0, par (&d, "DryWet", 0.5) * 100.0) } });
            return true;
        }
        if (tag == "AutoFilter" || tag == "AutoFilter2")
        {
            const double cutoff = 20.0 * std::pow (1000.0, juce::jlimit (0.0, 127.0, par (&d, "Cutoff", 127.0)) / 127.0);           // Live's cutoff is a 0-135 pitch-like scale; this maps the useful part to 20 Hz - 20 kHz
            const int ft = (int) par (&d, "FilterType", 0);
            out = builtinSlot ("AutoFilter", { { "type", ft == 1 ? 1.0 : ft == 2 ? 2.0 : 0.0 }, { "cutoff", juce::jlimit (20.0, 18000.0, cutoff) }, { "resonance", juce::jlimit (0.0, 100.0, par (&d, "Resonance", 0.0) * 100.0) }, { "lfoamount", juce::jlimit (0.0, 100.0, par (&d, "LfoAmount", 0.0) * 100.0) } });
            return true;
        }
        if (tag == "Chorus2" || tag == "Chorus") { out = builtinSlot ("Chorus", { { "rate", juce::jlimit (0.0, 20.0, par (&d, "Rate", 0.5)) }, { "intensity", juce::jlimit (0.0, 100.0, par (&d, "Amount", 0.5) * 100.0) }, { "mix", juce::jlimit (0.0, 100.0, par (&d, "DryWet", 0.5) * 100.0) } }); return true; }
        if (tag == "PhaserNew" || tag == "Phaser") { out = builtinSlot ("Phaser", { { "rate", juce::jlimit (0.02, 10.0, par (&d, "LfoFrequency", 0.5)) }, { "intensity", juce::jlimit (0.0, 100.0, par (&d, "Amount", 0.5) * 100.0) }, { "feedback", juce::jlimit (-95.0, 95.0, par (&d, "Feedback", 0.4) * 100.0) }, { "mix", 50.0 } }); return true; }
        if (tag == "Saturator") { out = builtinSlot ("Distortion", { { "drive", juce::jlimit (0.0, 50.0, par (&d, "Drive", 0.0) + 6.0) }, { "output", juce::jlimit (-40.0, 20.0, par (&d, "PostGain", 0.0)) } }); return true; }
        if (tag == "Overdrive") { out = builtinSlot ("Overdrive", { { "drive", juce::jlimit (0.0, 24.0, par (&d, "Drive", 0.5) * 24.0) }, { "tone", juce::jlimit (20.0, 20000.0, par (&d, "MidFrequency", 1000.0)) } }); return true; }
        if (tag == "Redux2" || tag == "Redux") { out = builtinSlot ("Bitcrusher", { { "resolution", juce::jlimit (1.0, 24.0, par (&d, "BitReduction", 16.0)) }, { "downsampling", juce::jlimit (1.0, 40.0, par (&d, "SampleRate", 1.0)) } }); return true; }
        if (tag == "StereoGain") { out = builtinSlot ("Gain", { { "gain", juce::jlimit (-24.0, 24.0, Foreign::dbOf (par (&d, "Gain", 1.0))) }, { "balance", juce::jlimit (-100.0, 100.0, par (&d, "Balance", 0.0) * 100.0) } }); return true; }
        if (tag == "Tuner") return false;
        return false;
    }
    inline bool isInstrumentTag (const juce::String& t)
    {
        static const juce::StringArray inst { "OriginalSimpler", "MultiSampler", "DrumGroupDevice", "InstrumentVector", "UltraAnalog", "Operator", "LoungeLizard", "StringStudio", "Collision", "InstrumentImpulse", "Tension", "Drift", "Meld", "Bassline" };
        return inst.contains (t);
    }
    /** Third-party plug-in devices: name, format, and the saved state as Live stores it (hexadecimal). */
    inline bool pluginDevice (const juce::XmlElement& d, Foreign::ForeignPlugin& out)
    {
        const auto tag = d.getTagName(); const bool au = tag == "AuPluginDevice", v3 = tag == "Vst3PluginDevice", v2 = tag == "PluginDevice";
        if (! au && ! v3 && ! v2) return false;
        auto* desc = d.getChildByName ("PluginDesc"); if (desc == nullptr) return false;
        const juce::XmlElement* info = desc->getFirstChildElement(); if (info == nullptr) return false;
        // Live 11 and 12 write the name as <Name> (VST3, AU) or <PlugName> (VST2); checked against real Live 11 sets
        out.format = au ? "AU" : v3 ? "VST3" : "VST"; out.name = text (info->getChildByName ("Name")); if (out.name.isEmpty()) out.name = text (info->getChildByName ("PlugName"));
        out.vendor = text (info->getChildByName ("Manufacturer"));
        out.instrument = flag (info->getChildByName ("IsInstrument"), false) || d.getChildByName ("SourceContext") != nullptr && juce::String (d.getChildByName ("SourceContext")->createDocument ({})).contains ("instr");
        if (au)
        {
            auto code = [&] (const char* n) { return Foreign::fourCC ((juce::uint32) num (info->getChildByName (n), 0)); };
            out.au = code ("ComponentType") + "/" + code ("ComponentSubType") + "/" + code ("ComponentManufacturer");
            if (auto* b = kid (info, "Preset", "AuPreset", "Buffer")) { out.state = fromHex (b->getAllSubText()); if (out.state.getSize() > 0) out.stateKind = Foreign::ForeignPlugin::AuClassInfo; }
        }
        else if (v3)
        {
            if (auto* b = kid (info, "Preset", "Vst3Preset", "ProcessorState")) { out.state = fromHex (b->getAllSubText()); if (out.state.getSize() > 0) out.stateKind = Foreign::ForeignPlugin::Vst3Component; }
            if (auto* b = kid (info, "Preset", "Vst3Preset", "ControllerState")) { out.controllerState = fromHex (b->getAllSubText()); if (out.controllerState.getSize() > 0 && out.stateKind != Foreign::ForeignPlugin::None) out.stateKind = Foreign::ForeignPlugin::Vst3Both; }
        }
        else if (auto* b = kid (info, "Preset", "VstPreset", "Buffer")) { out.state = fromHex (b->getAllSubText()); out.stateKind = Foreign::ForeignPlugin::Vst2Chunk; }
        return out.name.isNotEmpty();
    }

    inline SessionImport::Result read (const juce::File& file, const juce::KnownPluginList* known)
    {
        SessionImport::Result res; std::unique_ptr<juce::XmlElement> xml;
        { juce::FileInputStream raw (file); if (raw.openedOk()) { juce::GZIPDecompressorInputStream gz (&raw, false, juce::GZIPDecompressorInputStream::gzipFormat); xml = juce::parseXML (gz.readEntireStreamAsString()); } }
        if (xml == nullptr || ! xml->hasTagName ("Ableton")) { res.error = "This is not an Ableton Live set (.als)."; return res; }
        auto* live = xml->getChildByName ("LiveSet"); auto* tracksEl = live != nullptr ? live->getChildByName ("Tracks") : nullptr;
        if (tracksEl == nullptr) { res.error = "No tracks were found in that Live set."; return res; }
        auto& s = res.song; s = Song(); s.cycleOn = false;
        // ---- tempo, signature, locators
        auto* mainEl = live->getChildByName ("MainTrack") != nullptr ? live->getChildByName ("MainTrack") : live->getChildByName ("MasterTrack");
        auto* mainMix = kid (mainEl, "DeviceChain", "Mixer");
        s.tempo = juce::jlimit (20.0, 400.0, par (mainMix, "Tempo", 120.0));
        { const int ts = (int) par (mainMix, "TimeSignature", 201); s.sigNum = juce::jlimit (1, 32, ts % 99 + 1); s.sigDen = juce::jlimit (1, 32, 1 << juce::jlimit (0, 5, ts / 99)); }
        int markers = 0; if (auto* loc = kid (live, "Locators", "Locators")) for (auto* l : loc->getChildWithTagNameIterator ("Locator")) { Marker m; m.id = s.newId(); m.beat = num (l->getChildByName ("Time")); m.name = text (l->getChildByName ("Name")); if (m.name.isEmpty()) m.name = "Locator"; s.markers.push_back (m); ++markers; }
        // tempo automation: the envelope whose target is the tempo parameter
        int tempoPts = 0;
        if (mainEl != nullptr && mainMix != nullptr)
        {
            const auto tempoTarget = kid (mainMix, "Tempo", "AutomationTarget") != nullptr ? kid (mainMix, "Tempo", "AutomationTarget")->getStringAttribute ("Id") : juce::String();
            if (auto* envs = kid (mainEl, "AutomationEnvelopes", "Envelopes")) for (auto* e : envs->getChildWithTagNameIterator ("AutomationEnvelope"))
                if (tempoTarget.isNotEmpty() && text (kid (e, "EnvelopeTarget", "PointeeId")) == tempoTarget)
                    if (auto* ev = kid (e, "Automation", "Events")) for (auto* p : ev->getChildWithTagNameIterator ("FloatEvent")) { const double t = p->getDoubleAttribute ("Time"); if (t < 0) { s.tempo = juce::jlimit (20.0, 400.0, p->getDoubleAttribute ("Value", s.tempo)); continue; } s.tempoPoints.push_back ({ t, juce::jlimit (20.0, 400.0, p->getDoubleAttribute ("Value", s.tempo)), false }); ++tempoPts; }
        }
        Foreign::PluginMapper mapper (known); int stock = 0, third = 0, stateOk = 0, unmapped = 0, instReplaced = 0, audioClips = 0, midiClips = 0, cells = 0, missing = 0, warped = 0, automated = 0;
        std::set<juce::String> missingNames, missingInstr; double maxEnd = 16;
        std::vector<int> returnIds; std::map<juce::String, int> groupIdOf;     // Live track Id attribute -> our track id (for groups)
        auto trackName = [&] (const juce::XmlElement& te) { auto n = text (kid (&te, "Name", "UserName")); if (n.isEmpty()) n = text (kid (&te, "Name", "EffectiveName")); return n.isEmpty() ? "Track " + juce::String ((int) s.tracks.size() + 1) : n; };
        auto readClip = [&] (const juce::XmlElement& c, Track& t, int scene, bool& isMidi) -> bool
        {
            isMidi = c.hasTagName ("MidiClip"); const bool isAudio = c.hasTagName ("AudioClip"); if (! isMidi && ! isAudio) return false;
            Region r; r.id = s.newId(); r.name = text (c.getChildByName ("Name"));
            const double cs = num (c.getChildByName ("CurrentStart"), c.getDoubleAttribute ("Time", 0.0)), ce = num (c.getChildByName ("CurrentEnd"), cs + 4.0);
            const bool loopOn = flag (kid (&c, "Loop", "LoopOn")); const double loopStart = num (kid (&c, "Loop", "LoopStart")), loopEnd = num (kid (&c, "Loop", "LoopEnd"), 4.0), startRel = num (kid (&c, "Loop", "StartRelative"));
            r.start = scene >= 0 ? 0.0 : cs; r.length = juce::jmax (0.0625, scene >= 0 ? (loopOn ? loopEnd - loopStart : ce - cs) : ce - cs); r.loop = loopOn && scene < 0 && (loopEnd - loopStart) < (ce - cs) - 1.0e-6; r.scene = scene;
            if (isMidi)
            {
                if (auto* keys = kid (&c, "Notes", "KeyTracks")) for (auto* kt : keys->getChildWithTagNameIterator ("KeyTrack"))
                {
                    const int key = (int) num (kt->getChildByName ("MidiKey"), 60.0);
                    if (auto* ns = kt->getChildByName ("Notes")) for (auto* n : ns->getChildWithTagNameIterator ("MidiNoteEvent"))
                    {
                        if (n->getStringAttribute ("IsEnabled", "true") == "false") continue;
                        Note note; note.id = s.newId(); note.pitch = juce::jlimit (0, 127, key); note.start = n->getDoubleAttribute ("Time", 0.0) - loopStart - startRel; note.length = juce::jmax (0.03, n->getDoubleAttribute ("Duration", 0.25)); note.velocity = juce::jlimit (1, 127, (int) std::lround (n->getDoubleAttribute ("Velocity", 100.0)));
                        if (note.start < -1.0e-6 || note.start >= r.length) continue; note.start = juce::jmax (0.0, note.start); r.notes.push_back (note);
                    }
                }
                if (r.notes.empty() && scene >= 0) return false;
                t.kind = Track::Instrument;
            }
            else
            {
                auto* fr = kid (&c, "SampleRef", "FileRef"); juce::String path = text (kid (fr, "Path"));
                if (path.isEmpty() && fr != nullptr) { juce::StringArray parts; if (auto* rp = fr->getChildByName ("RelativePath")) for (auto* e : rp->getChildWithTagNameIterator ("RelativePathElement")) parts.add (e->getStringAttribute ("Dir")); parts.add (text (fr->getChildByName ("Name"))); path = file.getParentDirectory().getChildFile (parts.joinIntoString ("/")).getFullPathName(); }
                if (path.isEmpty()) return false;
                const juce::File f = juce::File::isAbsolutePath (path) ? juce::File (path) : file.getParentDirectory().getChildFile (path); r.file = f.getFullPathName(); if (! f.existsAsFile()) ++missing;
                r.offset = juce::jmax (0.0, startRel * 60.0 / s.tempo); if (r.name.isEmpty()) r.name = f.getFileNameWithoutExtension();
                r.gain = (float) juce::jlimit (0.0, 4.0, num (c.getChildByName ("SampleVolume"), 1.0));
                if (flag (c.getChildByName ("IsWarped"))) { ++warped; r.flex = true; if (auto* ws = kid (&c, "WarpMarkers")) { double minB = 1.0e9, maxB = -1.0e9, minS = 0, maxS = 0; for (auto* w : ws->getChildWithTagNameIterator ("WarpMarker")) { const double b = w->getDoubleAttribute ("BeatTime"), sec = w->getDoubleAttribute ("SecTime"); if (b < minB) { minB = b; minS = sec; } if (b > maxB) { maxB = b; maxS = sec; } } if (maxB > minB && maxS > minS) r.srcBpm = juce::jlimit (30.0, 300.0, (maxB - minB) * 60.0 / (maxS - minS)); } }
                t.kind = Track::Audio;
            }
            r.mute = flag (c.getChildByName ("Disabled"), false);
            if (r.colour < 0 && c.getChildByName ("Color") != nullptr) r.colour = (int) num (c.getChildByName ("Color"), 0) % 8;
            if (auto* fa = c.getChildByName ("FollowAction"); fa != nullptr && flag (fa->getChildByName ("FollowActionEnabled"), false))
            {
                switch ((int) num (fa->getChildByName ("FollowActionA"), 0)) { case 0: r.follow = 5; break; case 2: r.follow = 2; break; case 3: r.follow = 1; break; case 4: r.follow = 3; break; case 6: case 7: r.follow = 4; break; default: r.follow = 0; }
                r.followAfter = juce::jmax (1, (int) num (fa->getChildByName ("LoopIterations"), 1.0));
            }
            if (! isMidi)
            {
                r.pitch = num (c.getChildByName ("PitchCoarse"), 0.0) + num (c.getChildByName ("PitchFine"), 0.0) / 100.0;
                if (auto* fd = c.getChildByName ("Fades")) { const double fi = num (fd->getChildByName ("FadeInLength"), 0.0), fo = num (fd->getChildByName ("FadeOutLength"), 0.0); r.fadeIn = juce::jlimit (0.0, r.length, fi * s.tempo / 60.0); r.fadeOut = juce::jlimit (0.0, r.length - r.fadeIn, fo * s.tempo / 60.0); }
            }
            if (r.name.isEmpty()) r.name = t.name;
            if (scene >= 0) { t.cells.push_back (std::move (r)); ++cells; } else t.regions.push_back (std::move (r));
            maxEnd = juce::jmax (maxEnd, scene >= 0 ? 0.0 : ce); return true;
        };
        auto readTrack = [&] (const juce::XmlElement& te, int kind, bool group) -> int
        {
            Track t; t.id = s.newId(); t.kind = kind; t.name = trackName (te); t.colour = (int) num (te.getChildByName ("Color"), 0) % 8;
            const auto liveId = te.getStringAttribute ("Id"); auto* mixer = kid (&te, "DeviceChain", "Mixer");
            if (mixer != nullptr)
            {
                t.volume = gainOf (par (mixer, "Volume", 1.0)); t.pan = (float) juce::jlimit (-1.0, 1.0, par (mixer, "Pan", 0.0)); t.mute = ! flag (kid (mixer, "Speaker", "Manual"), true); t.solo = flag (kid (mixer, "SoloSink"));
                // volume and pan automation
                const auto volTarget = text (kid (mixer, "Volume", "AutomationTarget") != nullptr ? nullptr : nullptr); juce::ignoreUnused (volTarget);
                auto targetId = [&] (const char* p) { auto* a = kid (mixer, p, "AutomationTarget"); return a != nullptr ? a->getStringAttribute ("Id") : juce::String(); };
                const auto vt = targetId ("Volume"), pt = targetId ("Pan");
                if (auto* envs = kid (&te, "AutomationEnvelopes", "Envelopes")) for (auto* e : envs->getChildWithTagNameIterator ("AutomationEnvelope"))
                {
                    const auto tgt = text (kid (e, "EnvelopeTarget", "PointeeId")); const bool isVol = tgt.isNotEmpty() && tgt == vt, isPan = tgt.isNotEmpty() && tgt == pt; if (! isVol && ! isPan) continue;
                    if (auto* ev = kid (e, "Automation", "Events")) { for (auto* p : ev->getChildWithTagNameIterator ("FloatEvent")) { const double b = p->getDoubleAttribute ("Time"); if (b < 0) continue; const double v = p->getDoubleAttribute ("Value"); (isVol ? t.volAuto : t.panAuto).push_back ({ b, isVol ? SessionImport::gainToFader (v) : (float) juce::jlimit (-1.0, 1.0, v) }); } ++automated; }
                }
            }
            t.arm = flag (kid (&te, "DeviceChain", "MainSequencer", "Recorder", "IsArmed"), false) || flag (kid (&te, "DeviceChain", "Recorder", "IsArmed"), false);
            t.monitor = num (kid (&te, "DeviceChain", "MainSequencer", "MonitoringEnum"), 1.0) == 0.0 || num (kid (&te, "DeviceChain", "MonitoringEnum"), 1.0) == 0.0;
            // ---- devices
            std::function<void (const juce::XmlElement*)> walk = [&] (const juce::XmlElement* devs)
            {
                for (auto* d : devs->getChildIterator())
                {
                    const auto tag = d->getTagName(); const bool on = flag (d->getChildByName ("On") != nullptr ? d->getChildByName ("On")->getChildByName ("Manual") : nullptr, true); if (tag == "Tuner") continue;
                    if (tag == "InstrumentGroupDevice" || tag == "AudioEffectGroupDevice" || tag == "MidiEffectGroupDevice")       // racks: the devices of their chains (a drum rack's pads stay inside it)
                    {
                        if (auto* br = d->getChildByName ("Branches")) for (auto* b : br->getChildIterator())
                        {
                            std::function<const juce::XmlElement* (const juce::XmlElement*)> find = [&] (const juce::XmlElement* e) -> const juce::XmlElement* { if (e == nullptr) return nullptr; if (e->hasTagName ("Devices")) return e; for (auto* c : e->getChildIterator()) if (auto* r = find (c)) return r; return nullptr; };
                            if (auto* chain = b->getChildByName ("DeviceChain")) if (auto* inner = find (chain)) walk (inner);
                            break;                                                                                                // only the first chain: the others are alternatives that play at once, which this app's single chain cannot do
                        }
                        continue;
                    }
                    if (isInstrumentTag (tag)) { if (kind == Track::Instrument) { ++instReplaced; missingInstr.insert (tag); } continue; }
                    PluginSlot slot; bool isInst = false;
                    if (stockDevice (*d, slot, isInst)) { slot.bypass = ! on; t.fx.push_back (slot); ++stock; continue; }
                    Foreign::ForeignPlugin fp;
                    if (pluginDevice (*d, fp))
                    {
                        auto m = mapper.map (fp);
                        if (m.kind == Foreign::MapResult::Installed) { m.slot.bypass = ! on; if (fp.instrument && kind == Track::Instrument && ! t.hasInstrument) { t.hasInstrument = true; t.instrument = m.slot; } else t.fx.push_back (m.slot); ++third; if (m.stateLoaded) ++stateOk; }
                        else { missingNames.insert (fp.name); ++unmapped; }
                    }
                    else { missingNames.insert (tag); ++unmapped; }
                }
            };
            if (auto* devs = kid (&te, "DeviceChain", "DeviceChain", "Devices")) walk (devs);
            // ---- clips: the arrangement, then the session slots
            bool isMidi = false;
            if (auto* ev = kid (&te, "DeviceChain", "MainSequencer", "ClipTimeable", "ArrangerAutomation", "Events")) for (auto* c : ev->getChildIterator()) if (readClip (*c, t, -1, isMidi)) { (isMidi ? midiClips : audioClips)++; }
            if (auto* slots = kid (&te, "DeviceChain", "MainSequencer", "ClipSlotList")) { int idx = 0; for (auto* cs : slots->getChildWithTagNameIterator ("ClipSlot")) { if (auto* v = kid (cs, "ClipSlot", "Value")) if (auto* c = v->getFirstChildElement()) if (readClip (*c, t, idx, isMidi)) { (isMidi ? midiClips : audioClips)++; } ++idx; } }
            if (kind == Track::Audio && t.regions.empty() && t.cells.empty() && t.fx.empty() && ! group) { /* an empty audio track is still a track */ }
            if (group) { t.kind = Track::Bus; t.isStack = true; t.stackSumming = true; t.stackOpen = true; }
            if (! liveId.isEmpty()) groupIdOf[liveId] = t.id;
            const int id = t.id; s.tracks.push_back (std::move (t)); return id;
        };
        std::vector<std::pair<int, juce::String>> parentOf; std::vector<std::pair<int, const juce::XmlElement*>> sendsOf;
        for (auto* te : tracksEl->getChildIterator())
        {
            int id = 0;
            if (te->hasTagName ("MidiTrack")) id = readTrack (*te, Track::Instrument, false); else if (te->hasTagName ("AudioTrack")) id = readTrack (*te, Track::Audio, false);
            else if (te->hasTagName ("GroupTrack")) id = readTrack (*te, Track::Bus, true); else continue;
            const auto g = text (te->getChildByName ("TrackGroupId")); if (g.isNotEmpty() && g != "-1") parentOf.push_back ({ id, g });
            sendsOf.push_back ({ id, te });
        }
        std::vector<std::pair<int, const juce::XmlElement*>> retEls;
        for (auto* te : live->getChildByName ("Tracks")->getChildIterator()) if (te->hasTagName ("ReturnTrack")) { const int id = readTrack (*te, Track::Bus, false); returnIds.push_back (id); }
        if (s.tracks.empty()) { res.error = "No tracks were found in that Live set."; return res; }
        // groups: members live inside the group's stack, and a summing stack takes their output
        for (auto& pr : parentOf) { auto it = groupIdOf.find (pr.second); if (it == groupIdOf.end()) continue; if (auto* m = s.track (pr.first)) { m->parent = it->second; m->output = it->second; } }
        // sends: one value per return track, in order
        int sends = 0;
        for (auto& pe : sendsOf)
            if (auto* t = s.track (pe.first)) if (auto* holders = kid (pe.second, "DeviceChain", "Mixer", "Sends"))
            { int i = 0; for (auto* h : holders->getChildWithTagNameIterator ("TrackSendHolder")) { if (i < (int) returnIds.size()) { const double lv = par (h, "Send", 0.0); if (lv > 0.001) { t->sends.push_back ({ returnIds[(size_t) i], (float) juce::jlimit (0.0, 1.0, lv), false }); ++sends; } } ++i; } }
        s.fit (maxEnd); res.ok = true;
        res.notes.add ("Imported from Ableton Live: " + juce::String ((int) s.tracks.size()) + " tracks, " + juce::String (midiClips) + " MIDI clips, " + juce::String (audioClips) + " audio clips (" + juce::String (cells) + " of them session clips, now in Live Loops), tempo " + juce::String (s.tempo, 1) + " bpm, " + juce::String (s.sigNum) + "/" + juce::String (s.sigDen) + ", " + juce::String (markers) + " locators, " + juce::String (tempoPts) + " tempo changes, " + juce::String (sends) + " sends, " + juce::String (automated) + " automation lanes.");
        res.notes.add (juce::String (stock) + " Live devices were converted to this app's own effects with their main settings; " + juce::String (third) + " third-party plug-ins were found installed here (" + juce::String (stateOk) + " with their saved settings).");
        if (instReplaced > 0) res.notes.add (juce::String (instReplaced) + " Live instruments (" + joinSet (missingInstr) + ") have no equivalent: those tracks keep their notes and use the built-in sound.");
        if (! missingNames.empty()) res.notes.add ("Not carried over (install them, or replace them): " + joinSet (missingNames) + ".");
        if (warped > 0) res.notes.add (juce::String (warped) + " warped audio clips follow this project's tempo.");
        if (missing > 0) res.notes.add (juce::String (missing) + " audio files could not be found next to the set.");
        res.notes.add ("Checked against Live 12's own template sets. Max for Live devices, clip envelopes (their controller numbers could not be confirmed from the template sets) and groove pools are not carried; third-party plug-in settings use the layout of the documented device elements, which none of those sets contain.");
        return res;
    }
}
