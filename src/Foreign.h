#pragma once
// The architecture for opening projects made in other DAWs.
//
//   file  --detect-->  Format  --reader-->  Song (the app's own model) + Report
//                                  |
//                                  +-- every plug-in the file mentions becomes a ForeignPlugin, and PluginMapper turns it into one of
//                                      1. the same plug-in installed here (AU by type/subtype/manufacturer, VST3 or VST by name), with its saved state
//                                         converted to the form this app's plug-in host loads (AU: the ClassInfo property list as it is; VST3: JUCE's
//                                         IComponent/IEditController wrapper),
//                                      2. one of the app's own effects when the plug-in is a stock device of the other DAW (EQ, compressor, reverb...) with its
//                                         main settings converted, or
//                                      3. nothing: it is listed in the report by name, so the user knows what to install.
//
// Each reader states honestly what it carries; Capabilities is that statement and is also what the Import dialog shows.

#include <juce_audio_processors/juce_audio_processors.h>
#include <map>
#include "Model.h"

namespace Foreign
{
    enum class Format { Unknown, Logic, GarageBand, ProTools, Cubase, Nuendo, StudioOne, Reaper, FLStudio, Audacity, Ableton, Bitwig, DawProject, Ardour, Lmms, Otio, Cakewalk, Midi };

    struct Capabilities
    {
        enum Level { None, Partial, Full };
        Level tracks = None, audio = None, midi = None, tempo = None, markers = None, mixer = None, automation = None, pluginsNamed = None, pluginState = None, stockDevices = None, groups = None;
        juce::String maker, how;              // who makes the DAW; how it is read ("written from the open spec", "read from real files", "through the exchange format")
        bool verifiedOnRealFiles = false;
    };

    struct FormatInfo { Format id; const char* name; const char* extensions; Capabilities caps; };

    inline const std::vector<FormatInfo>& registry()
    {
        using C = Capabilities; static const auto F = C::Full; static const auto P = C::Partial; static const auto N = C::None;
        static const std::vector<FormatInfo> v = {
            { Format::Reaper,     "REAPER",                     "rpp;rpp-bak",            { F, F, F, F, F, F, P, F, P, P, F, "Cockos", "text format; checked on real Reaper 5 and 7 projects", true } },
            { Format::Ableton,    "Ableton Live",               "als",                    { F, F, F, F, F, F, P, F, F, F, F, "Ableton", "gzip XML, checked against Live 12's own template sets", true } },
            { Format::DawProject, "DAWproject (Bitwig, Cubase 13+, Nuendo 13+, Studio One 6+, FL Studio 2025+)", "dawproject", { F, F, F, F, F, F, F, F, F, P, F, "open standard", "the open exchange format", false } },
            { Format::Logic,      "Logic Pro",                  "logicx",                 { F, F, F, F, F, F, P, F, F, N, F, "Apple", "package: ProjectData read as records (tempo and meter maps, markers, arrange rows with names, audio and MIDI regions, notes, controllers, mixer, sends, inserts); checked on 40 real projects", true } },
            { Format::GarageBand, "GarageBand",                 "band",                   { F, F, F, F, F, F, P, F, F, N, F, "Apple", "package like Logic's; checked on GarageBand's own templates", true } },
            { Format::StudioOne,  "Studio One",                 "song",                   { F, P, N, F, P, F, N, P, P, N, N, "PreSonus", "zip of XML; tracks, channels, inserts and instruments checked on a real Studio One 7 song; clips are not verified", true } },
            { Format::FLStudio,   "FL Studio",                  "flp",                    { F, F, F, F, F, F, N, P, N, N, N, "Image-Line", "event stream; checked on a real FL Studio 20.8.4 project: mixer inserts, sends, channels, patterns, playlist, markers", true } },
            { Format::Audacity,   "Audacity",                   "aup3;aup",               { F, F, N, N, F, F, N, N, N, N, N, "Audacity Team", "aup3 database and legacy aup with .au blocks and aliased files, checked on real files: tracks, stereo pairs, clips, trims, gain, pan, mute, solo", true } },
            { Format::Ardour,     "Ardour",                     "ardour",                 { F, F, F, F, F, F, P, F, P, P, F, "Ardour", "XML; checked on Ardour's own test sessions and real Ardour 5.12 sessions (tempo changes, markers, automation, thousands of regions); version 6+ is not checked", true } },
            { Format::ProTools,   "Pro Tools",                  "ptx;ptf;pts;txt",        { F, F, F, P, F, N, N, P, N, N, N, "Avid", "session files (scrambled) checked on real sessions from Pro Tools 5 to 12; Session Info as Text checked on real exports", true } },
            { Format::Cubase,     "Cubase",                     "cpr",                    { P, P, N, N, N, N, N, N, N, N, N, "Steinberg", "chunk file scanned for the audio pool; arrangement not decoded: DAWproject export is the full route", false } },
            { Format::Nuendo,     "Nuendo",                     "npr",                    { P, P, N, N, N, N, N, N, N, N, N, "Steinberg", "chunk file scanned for the audio pool; DAWproject export (13+) is the full route", false } },
            { Format::Cakewalk,   "Cakewalk",                   "cwp",                    { P, P, N, N, N, N, N, N, N, N, N, "BandLab", "chunk file scanned for audio file references only", false } },
            { Format::Lmms,       "LMMS",                       "mmp;mmpz",               { F, F, F, F, N, F, N, N, N, N, N, "LMMS", "XML", true } },
            { Format::Otio,       "OpenTimelineIO",             "otio",                   { F, F, N, F, F, N, N, N, N, N, N, "ASWF", "JSON", true } },
            { Format::Midi,       "Standard MIDI file",         "mid;midi",               { F, N, F, F, F, N, N, N, N, N, N, "MMA", "standard", true } },
        };
        return v;
    }

    inline const FormatInfo* info (Format f) { for (auto& i : registry()) if (i.id == f) return &i; return nullptr; }

    /** What a file is, from its name, its first bytes and (for packages) what is inside. */
    inline Format detect (const juce::File& f)
    {
        const auto ext = f.getFileExtension().trimCharactersAtStart (".").toLowerCase();
        if (f.isDirectory()) { if (ext == "logicx") return Format::Logic; if (ext == "band") return Format::GarageBand; if (f.getChildFile ("Alternatives").isDirectory()) return Format::Logic; if (f.getChildFile ("projectData").existsAsFile()) return Format::GarageBand; return Format::Unknown; }
        juce::MemoryBlock head; { juce::FileInputStream in (f); if (in.openedOk()) { head.setSize (64); head.setSize ((size_t) in.read (head.getData(), 64)); } }
        const auto* b = (const unsigned char*) head.getData(); const size_t n = head.getSize();
        auto startsWith = [&] (const char* s) { const size_t l = std::strlen (s); return n >= l && std::memcmp (b, s, l) == 0; };
        if (ext == "rpp" || ext == "rpp-bak" || startsWith ("<REAPER_PROJECT")) return Format::Reaper;
        if (ext == "als" || (n > 2 && b[0] == 0x1f && b[1] == 0x8b)) { if (ext == "als") return Format::Ableton; }
        if (ext == "dawproject") return Format::DawProject;
        if (ext == "song" && startsWith ("PK")) return Format::StudioOne;
        if (ext == "flp" || startsWith ("FLhd")) return Format::FLStudio;
        if (ext == "aup3" || startsWith ("SQLite format 3")) return Format::Audacity;
        if (ext == "aup") return Format::Audacity;
        if (ext == "ardour") return Format::Ardour;
        if (ext == "ptx" || ext == "ptf" || ext == "pts") return Format::ProTools;
        if (ext == "txt" && f.loadFileAsString().contains ("SESSION NAME:")) return Format::ProTools;     // Pro Tools' "Session Info as Text"
        if (ext == "cpr") return Format::Cubase; if (ext == "npr") return Format::Nuendo;
        if (ext == "mmp" || ext == "mmpz") return Format::Lmms;
        if (ext == "otio") return Format::Otio;
        if (ext == "mid" || ext == "midi" || startsWith ("MThd")) return Format::Midi;
        if (ext == "cwp" || ext == "cwb") return Format::Cakewalk;
        return Format::Unknown;
    }

    inline juce::String describe (Format f)
    {
        auto* i = info (f); if (i == nullptr) return "Unknown format.";
        auto lv = [] (Capabilities::Level l) { return l == Capabilities::Full ? "yes" : l == Capabilities::Partial ? "partly" : "no"; };
        auto& c = i->caps;
        return juce::String (i->name) + " (" + c.maker + ", " + c.how + ")\n  tracks " + lv (c.tracks) + ", audio " + lv (c.audio) + ", MIDI " + lv (c.midi) + ", tempo/signature " + lv (c.tempo) + ", markers " + lv (c.markers) + ", mixer " + lv (c.mixer)
             + ", automation " + lv (c.automation) + "\n  plug-ins by name " + lv (c.pluginsNamed) + ", plug-in settings " + lv (c.pluginState) + ", stock devices converted " + lv (c.stockDevices) + ", groups " + lv (c.groups) + (c.verifiedOnRealFiles ? "\n  checked against real files" : "\n  not checked against real files from this DAW");
    }

    // ------------------------------------------------------------------------------------------------ plug-ins
    struct ForeignPlugin
    {
        juce::String name, vendor, format;           // format: "AU", "VST3", "VST", or empty
        juce::String au;                              // for AU: "type/subtype/manufacturer" as four-character codes, e.g. "aufx/Pq4 /FabF"
        juce::String vst3Uid;                         // VST3 class id, when the file has one
        juce::MemoryBlock state;                      // the plug-in's saved state, in the form the other DAW kept it
        enum StateKind { None, AuClassInfo, Vst3Component, Vst3Both, Vst2Chunk, Opaque } stateKind = None;
        juce::MemoryBlock controllerState;            // VST3: the edit controller's state when kept separately
        bool instrument = false, enabled = true;
    };

    inline juce::String fourCC (juce::uint32 v) { char c[5] = { (char) (v >> 24), (char) (v >> 16), (char) (v >> 8), (char) v, 0 }; return juce::String::fromUTF8 (c, 4); }

    /** The state in the form this app's plug-in host loads. */
    inline juce::String hostState (const ForeignPlugin& p)
    {
        switch (p.stateKind)
        {
            case ForeignPlugin::AuClassInfo: return p.state.toBase64Encoding();         // the AU host reads the property list as it is
            case ForeignPlugin::Vst3Component: case ForeignPlugin::Vst3Both:
            {
                juce::XmlElement x ("VST3PluginState"); x.createNewChildElement ("IComponent")->addTextElement (p.state.toBase64Encoding());
                if (p.controllerState.getSize() > 0) x.createNewChildElement ("IEditController")->addTextElement (p.controllerState.toBase64Encoding());
                juce::MemoryBlock out; juce::AudioProcessor::copyXmlToBinary (x, out); return out.toBase64Encoding();
            }
            default: return {};                                                           // VST2 chunks and opaque blobs are not loadable across hosts
        }
    }

    struct MapResult { enum Kind { Installed, Stock, Missing } kind = Missing; PluginSlot slot; bool stateLoaded = false; };

    class PluginMapper
    {
    public:
        explicit PluginMapper (const juce::KnownPluginList* k) : known (k) {}
        std::function<bool (const ForeignPlugin&, PluginSlot&)> stock;        // the importer's own table for the DAW's stock devices

        MapResult map (const ForeignPlugin& p) const
        {
            MapResult r;
            if (stock && stock (p, r.slot)) { r.kind = MapResult::Stock; return r; }
            if (known != nullptr)
            {
                const juce::PluginDescription* best = nullptr; int score = 0;
                for (auto& d : known->getTypes())
                {
                    if (d.isInstrument != p.instrument && p.instrument) continue;
                    int s = 0;
                    if (p.format == "AU" && p.au.isNotEmpty() && d.pluginFormatName == "AudioUnit")
                    {
                        const auto parts = juce::StringArray::fromTokens (p.au, "/", "");
                        if (parts.size() == 3 && d.fileOrIdentifier.containsIgnoreCase (parts[0] + "," + parts[1] + "," + parts[2])) s = 100;
                    }
                    if (s == 0 && p.name.isNotEmpty() && d.name.equalsIgnoreCase (p.name)) s = 10 + (p.format.isNotEmpty() && d.pluginFormatName.containsIgnoreCase (p.format) ? 5 : 0);
                    if (s == 0 && p.name.isNotEmpty() && d.descriptiveName.equalsIgnoreCase (p.name)) s = 8;
                    if (s > score) { score = s; best = &d; }
                }
                if (best != nullptr)
                {
                    r.kind = MapResult::Installed; r.slot = { best->name, best->createXml()->toString(), {} };
                    const bool formatMatches = (p.stateKind == ForeignPlugin::AuClassInfo && best->pluginFormatName == "AudioUnit") || ((p.stateKind == ForeignPlugin::Vst3Component || p.stateKind == ForeignPlugin::Vst3Both) && best->pluginFormatName == "VST3");
                    if (formatMatches) { r.slot.state = hostState (p); r.stateLoaded = r.slot.state.isNotEmpty(); }
                }
            }
            return r;
        }
    private:
        const juce::KnownPluginList* known;
    };


    /** A property list (XML or binary) that the system accepts; used to check state that was cut out of another DAW's chunk. */
    inline bool validPlist (const void* data, size_t n)
    {
       #if JUCE_MAC
        CFDataRef d = CFDataCreate (nullptr, (const UInt8*) data, (CFIndex) n);
        CFErrorRef err = nullptr;
        CFPropertyListRef pl = CFPropertyListCreateWithData (nullptr, d, kCFPropertyListImmutable, nullptr, &err);
        const bool ok = pl != nullptr && CFGetTypeID (pl) == CFDictionaryGetTypeID();
        if (pl) CFRelease (pl); if (err) CFRelease (err); CFRelease (d);
        return ok;
       #else
        juce::ignoreUnused (data, n); return false;
       #endif
    }

    /** Looks in a decoded plug-in chunk for an Audio Unit ClassInfo property list (the chunk of a host that stores it whole). Returns an empty block when there is none. */
    inline juce::MemoryBlock findClassInfo (const juce::MemoryBlock& chunk)
    {
        const auto* d = (const unsigned char*) chunk.getData(); const size_t n = chunk.getSize();
        for (size_t i = 0; i + 8 < n; ++i)
        {
            const bool bin = std::memcmp (d + i, "bplist00", 8) == 0, xml = std::memcmp (d + i, "<?xml", 5) == 0;
            if (! bin && ! xml) continue;
            for (size_t cut = 0; cut < 48 && cut < n - i; ++cut)             // the plist may be followed by a few bytes of the host's own trailer
                if (validPlist (d + i, n - i - cut))
                {
                    size_t len = n - i - cut;
                    if (xml) { for (size_t e = i; e + 8 <= n; ++e) if (std::memcmp (d + e, "</plist>", 8) == 0) { len = e + 8 - i; break; } }       // the XML parser tolerates trailing bytes; do not keep them
                    return juce::MemoryBlock (d + i, len);
                }
        }
        return {};
    }

    /** Reads a .vstpreset (the VST3 preset file: header, then chunks named Comp and Cont) into the component and controller states. */
    inline bool parseVst3Preset (const juce::MemoryBlock& mb, ForeignPlugin& p)
    {
        const auto* d = (const unsigned char*) mb.getData(); const size_t n = mb.getSize(); if (n < 48 || std::memcmp (d, "VST3", 4) != 0) return false;
        auto le64 = [&] (size_t o) { juce::uint64 v = 0; for (int i = 7; i >= 0; --i) v = (v << 8) | d[o + (size_t) i]; return v; };
        auto le32 = [&] (size_t o) { return (juce::uint32) d[o] | (juce::uint32) d[o + 1] << 8 | (juce::uint32) d[o + 2] << 16 | (juce::uint32) d[o + 3] << 24; };
        p.vst3Uid = juce::String::fromUTF8 ((const char*) d + 8, 32); const juce::uint64 list = le64 (40);
        if (list + 8 > n || std::memcmp (d + list, "List", 4) != 0) return false;
        const juce::uint32 count = le32 ((size_t) list + 4); bool any = false;
        for (juce::uint32 i = 0; i < count; ++i)
        {
            const size_t e = (size_t) list + 8 + i * 20; if (e + 20 > n) break; const auto off = le64 (e + 4), size = le64 (e + 12); if (off + size > n) continue;
            if (std::memcmp (d + e, "Comp", 4) == 0) { p.state = juce::MemoryBlock (d + off, (size_t) size); any = true; }
            else if (std::memcmp (d + e, "Cont", 4) == 0) p.controllerState = juce::MemoryBlock (d + off, (size_t) size);
        }
        if (any) p.stateKind = p.controllerState.getSize() > 0 ? ForeignPlugin::Vst3Both : ForeignPlugin::Vst3Component;
        return any;
    }

    inline PluginSlot builtinSlot (const juce::String& effect, std::initializer_list<std::pair<const char*, double>> params)
    {
        juce::String st; for (auto& kv : params) st << kv.first << "=" << kv.second << ";";
        return { effect, juce::String ("builtin:") + effect, st };
    }

    inline double dbOf (double lin) { return lin > 1.0e-6 ? 20.0 * std::log10 (lin) : -120.0; }
}
