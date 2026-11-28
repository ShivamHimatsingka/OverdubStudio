#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <atomic>
#include <chrono>
#include <thread>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <semaphore.h>
#include <unistd.h>

// Out-of-process plug-in hosting.
//
// A plug-in can run in a helper process (this same executable, started with a special argument) instead of inside the app. The app
// keeps a "proxy" processor that looks like the plug-in to the rest of the program. For each block of audio the proxy copies the input
// into memory shared with the helper, wakes the helper, and waits for the result. If the plug-in crashes or hangs, only the helper
// dies: the proxy lets the sound pass through for a moment, starts a fresh helper, loads the plug-in again with the last saved state
// and carries on. A plug-in that keeps crashing is left switched off. The plug-in's own window is shown by the helper.
//
// Limits: a side-chain input is not available to a plug-in in its own process, MIDI output of the plug-in is not passed back, and the
// state restored after a crash is the one from the last save or state request.

namespace HostIPC
{
    inline const char* const uid = "overdubhost";
    constexpr int maxChannels = 8, maxBlock = 8192, maxParams = 256, midiBytes = 16384;

    struct Shared
    {
        std::atomic<std::uint32_t> req { 0 }, done { 0 };
        std::int32_t numSamples = 0, numChannels = 0, midiSize = 0, playing = 0, numerator = 4, denominator = 4, paramCount = 0, pad = 0;
        double bpm = 120.0, ppq = 0.0, timeSec = 0.0;
        std::atomic<std::uint32_t> paramVersion[maxParams];
        float paramValue[maxParams];
        float audio[maxChannels][maxBlock];
        std::uint8_t midi[midiBytes];
        std::int32_t midiOutSize = 0;
        std::uint8_t midiOut[8192];
    };
    static_assert (std::atomic<std::uint32_t>::is_always_lock_free, "shared-memory atomics must be lock free");

    inline juce::String b64 (const void* d, size_t n) { return juce::Base64::toBase64 (d, n); }
    inline bool unb64 (const juce::String& s, juce::MemoryBlock& out)
    {
        juce::MemoryOutputStream mo (out, false);
        return juce::Base64::convertFromBase64 (mo, s);
    }

    /** A tiny processor for tests: passes audio through and answers every note with the same note an octave higher (MIDI output). */
    class MidiEchoTest : public juce::AudioProcessor
    {
    public:
        MidiEchoTest() : juce::AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo()).withOutput ("Out", juce::AudioChannelSet::stereo())) {}
        const juce::String getName() const override { return "MidiEcho"; }
        void prepareToPlay (double, int) override {}
        void releaseResources() override {}
        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer& m) override
        {
            juce::MidiBuffer out;
            for (auto e : m) { auto msg = e.getMessage(); if (msg.isNoteOnOrOff()) { msg.setNoteNumber (juce::jmin (127, msg.getNoteNumber() + 12)); out.addEvent (msg, e.samplePosition); } }
            m.swapWith (out);
        }
        double getTailLengthSeconds() const override { return 0; }
        bool acceptsMidi() const override { return true; }
        bool producesMidi() const override { return true; }
        juce::AudioProcessorEditor* createEditor() override { return nullptr; }
        bool hasEditor() const override { return false; }
        int getNumPrograms() override { return 1; }
        int getCurrentProgram() override { return 0; }
        void setCurrentProgram (int) override {}
        const juce::String getProgramName (int) override { return {}; }
        void changeProgramName (int, const juce::String&) override {}
        void getStateInformation (juce::MemoryBlock&) override {}
        void setStateInformation (const void*, int) override {}
    };

    /** One plug-in per helper process. Runs inside the helper. */
    class Worker : public juce::ChildProcessWorker, private juce::AsyncUpdater, private juce::Timer
    {
    public:
        Worker() { juce::addDefaultFormatsToManager (formats); }
        ~Worker() override { shutdown(); }

        void handleMessageFromCoordinator (const juce::MemoryBlock& mb) override
        {
            { const juce::ScopedLock sl (lock); pending.add (mb.toString()); }
            triggerAsyncUpdate();
        }
        void handleConnectionLost() override { juce::Process::terminate(); }          // the app is gone or gave up on us: leave at once

    private:
        struct Proc : juce::Thread
        {
            Proc (Worker& w) : juce::Thread ("plug-in audio"), owner (w) {}
            void run() override { owner.audioLoop (*this); }
            Worker& owner;
        };
        struct PlayHead : juce::AudioPlayHead
        {
            Shared* s = nullptr;
            juce::Optional<PositionInfo> getPosition() const override
            {
                if (s == nullptr) return {};
                PositionInfo p;
                p.setBpm (s->bpm); p.setPpqPosition (s->ppq); p.setIsPlaying (s->playing != 0); p.setTimeInSeconds (s->timeSec);
                p.setTimeSignature (juce::AudioPlayHead::TimeSignature { s->numerator, s->denominator });
                return p;
            }
        };
        struct EditorWindow : juce::DocumentWindow
        {
            EditorWindow (juce::AudioProcessorEditor* ed, const juce::String& t, std::function<void()> closed)
                : juce::DocumentWindow (t, juce::Colours::darkgrey, juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton), onClose (std::move (closed))
            { setUsingNativeTitleBar (true); setContentOwned (ed, true); setResizable (ed->isResizable(), false); centreWithSize (getWidth(), getHeight()); setVisible (true); }
            void closeButtonPressed() override { setVisible (false); if (onClose) onClose(); }
            std::function<void()> onClose;
            PluginKeys::Forwarder keys;
        };
        struct ParamWatch : juce::AudioProcessorParameter::Listener
        {
            Worker* w = nullptr; int idx = 0;
            void parameterValueChanged (int, float v) override { w->noted (idx, v); }
            void parameterGestureChanged (int, bool) override {}
        };

        juce::AudioPluginFormatManager formats;
        juce::CriticalSection lock;
        juce::StringArray pending;
        std::unique_ptr<juce::AudioProcessor> plugin;
        std::unique_ptr<Proc> thread;
        std::unique_ptr<EditorWindow> window;
        Shared* shm = nullptr; sem_t* sem = nullptr;
        PlayHead playHead;
        std::vector<std::unique_ptr<ParamWatch>> watches;
        std::vector<float> lastKnown;
        std::vector<std::uint32_t> seenVersion;
        juce::CriticalSection changeLock;
        std::map<int, float> changed;
        juce::String pluginName;
        double rate = 44100; int block = 512;
        std::atomic<int> stallMs { 0 };
        int lastLatency = 0;

        void noted (int idx, float v)
        {
            if (idx < 0 || idx >= (int) lastKnown.size() || std::abs (lastKnown[(size_t) idx] - v) < 1.0e-6f) return;
            lastKnown[(size_t) idx] = v;
            const juce::ScopedLock sl (changeLock); changed[idx] = v;
        }
        void timerCallback() override
        {
            if (plugin != nullptr && plugin->getLatencySamples() != lastLatency) { lastLatency = plugin->getLatencySamples(); send ("lat\n" + juce::String (lastLatency)); }
            std::map<int, float> c; { const juce::ScopedLock sl (changeLock); c.swap (changed); }
            if (c.empty()) return;
            juce::String m = "pv";
            for (auto& kv : c) m << "\n" << kv.first << " " << juce::String (kv.second, 6);
            send (m);
        }
        void send (const juce::String& s) { sendMessageToCoordinator (juce::MemoryBlock (s.toRawUTF8(), s.getNumBytesAsUTF8())); }

        void shutdown()
        {
            stopTimer(); cancelPendingUpdate();
            if (thread != nullptr) { thread->signalThreadShouldExit(); if (sem != nullptr) sem_post (sem); thread->stopThread (2000); thread.reset(); }
            window.reset();
            if (plugin != nullptr) { for (size_t i = 0; i < watches.size() && i < (size_t) plugin->getParameters().size(); ++i) plugin->getParameters()[(int) i]->removeListener (watches[i].get()); }
            watches.clear(); plugin.reset();
            if (shm != nullptr) { munmap (shm, sizeof (Shared)); shm = nullptr; }
            if (sem != nullptr) { sem_close (sem); sem = nullptr; }
        }

        void handleAsyncUpdate() override
        {
            for (;;)
            {
                juce::String req;
                { const juce::ScopedLock sl (lock); if (pending.isEmpty()) return; req = pending[0]; pending.remove (0); }
                handle (req);
            }
        }

        void handle (const juce::String& req)
        {
            auto lines = juce::StringArray::fromLines (req);
            const auto cmd = lines[0];
            if (cmd == "load")
            {
                // load / shmName / semName / rate / block / description (XML on one line, or builtin:Name)
                const auto shmName = lines[1], semName = lines[2];
                rate = lines[3].getDoubleValue(); block = lines[4].getIntValue();
                const auto desc = lines[5];
                juce::String err;
                shutdown();
                int fd = shm_open (shmName.toRawUTF8(), O_RDWR, 0600);
                if (fd >= 0) { void* p = mmap (nullptr, sizeof (Shared), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); close (fd); if (p != MAP_FAILED) shm = static_cast<Shared*> (p); }
                sem = sem_open (semName.toRawUTF8(), 0);
                if (shm == nullptr || sem == SEM_FAILED) { sem = nullptr; send ("error\nshared memory could not be opened"); return; }
                playHead.s = shm;
                if (desc.startsWith ("builtin:"))
                {
                    const auto n = desc.fromFirstOccurrenceOf ("builtin:", false, false);
                    plugin = n == "BasicSynth" ? std::unique_ptr<juce::AudioProcessor> (std::make_unique<BasicSynth>()) : n == "MidiEcho" ? std::unique_ptr<juce::AudioProcessor> (std::make_unique<MidiEchoTest>()) : Builtin::create (n);
                    if (plugin == nullptr) err = "unknown built-in " + n;
                }
                else
                {
                    juce::PluginDescription d;
                    auto xml = juce::parseXML (desc);
                    if (xml == nullptr || ! d.loadFromXml (*xml)) err = "bad plug-in description";
                    else
                    {
                        std::unique_ptr<juce::AudioPluginInstance> inst = formats.createPluginInstance (d, rate, block, err);
                        plugin = std::move (inst);
                    }
                }
                if (plugin == nullptr) { send ("error\n" + (err.isEmpty() ? juce::String ("the plug-in could not be loaded") : err.replace ("\n", " "))); return; }
                plugin->setPlayHead (&playHead);
                plugin->setRateAndBufferSizeDetails (rate, block);
                plugin->prepareToPlay (rate, block);
                pluginName = plugin->getName(); lastLatency = plugin->getLatencySamples();
                const auto& params = plugin->getParameters();
                const int np = juce::jmin (maxParams, params.size());
                shm->paramCount = np;
                lastKnown.assign ((size_t) np, -1.0f); seenVersion.assign ((size_t) np, 0);
                for (int i = 0; i < np; ++i) { shm->paramVersion[i].store (0); shm->paramValue[i] = params[i]->getValue(); lastKnown[(size_t) i] = params[i]->getValue(); }
                watches.clear();
                for (int i = 0; i < np; ++i) { auto w = std::make_unique<ParamWatch>(); w->w = this; w->idx = i; params[i]->addListener (w.get()); watches.push_back (std::move (w)); }
                juce::String reply = "loaded\n" + juce::String (plugin->getTotalNumInputChannels()) + " " + juce::String (plugin->getTotalNumOutputChannels()) + " " + juce::String (plugin->getLatencySamples()) + " "
                                   + juce::String (plugin->acceptsMidi() ? 1 : 0) + " " + juce::String (plugin->hasEditor() ? 1 : 0) + " " + juce::String (plugin->getTailLengthSeconds(), 3) + " " + juce::String (plugin->getBusCount (true) > 1 ? 1 : 0) + " " + juce::String (plugin->producesMidi() ? 1 : 0)
                                   + "\n" + pluginName.replace ("\n", " ") + "\n" + juce::String (np);
                for (int i = 0; i < np; ++i)
                    reply << "\n" << params[i]->getName (40).replace ("|", "/").replace ("\n", " ") << "|" << (params[i]->isAutomatable() ? 1 : 0) << "|" << juce::String (params[i]->getDefaultValue(), 6) << "|" << juce::String (params[i]->getValue(), 6);
                thread = std::make_unique<Proc> (*this);
                thread->startThread (juce::Thread::Priority::highest);
                startTimerHz (30);
                send (reply);
            }
            else if (cmd == "prepare" && plugin != nullptr)
            {
                rate = lines[1].getDoubleValue(); block = lines[2].getIntValue();
                plugin->setRateAndBufferSizeDetails (rate, block); plugin->prepareToPlay (rate, block);
                send ("ok\n" + juce::String (plugin->getLatencySamples()));
            }
            else if (cmd == "getstate" && plugin != nullptr)
            {
                juce::MemoryBlock mb; plugin->getStateInformation (mb);
                send ("state\n" + b64 (mb.getData(), mb.getSize()));
            }
            else if (cmd == "setstate" && plugin != nullptr)
            {
                juce::MemoryBlock mb;
                if (unb64 (lines[1], mb)) plugin->setStateInformation (mb.getData(), (int) mb.getSize());
                for (int i = 0; i < (int) lastKnown.size() && i < plugin->getParameters().size(); ++i) { const float v = plugin->getParameters()[i]->getValue(); lastKnown[(size_t) i] = v; }
                send ("ok\n" + juce::String (plugin->getLatencySamples()));
            }
            else if (cmd == "editor" && plugin != nullptr)
            {
                if (lines[1] == "1")
                {
                    if (window == nullptr)
                        if (auto* ed = plugin->createEditorIfNeeded())
                        {
                            juce::Process::setDockIconVisible (true);
                            window = std::make_unique<EditorWindow> (ed, pluginName, [this] { send ("edclosed"); juce::Process::setDockIconVisible (false); });
                            // keys the plug-in does not use go to the app, which owns the shortcuts (this process has no menus of its own)
                            window->keys.send = [this] (const juce::KeyPress& k)
                            {
                                send ("key\n" + juce::String (k.getKeyCode()) + "\n" + juce::String (k.getModifiers().getRawFlags()) + "\n" + juce::String ((int) k.getTextCharacter()));
                                return true;
                            };
                            window->keys.close = [w = window.get()] { w->closeButtonPressed(); };
                            window->addKeyListener (&window->keys);
                        }
                    if (window != nullptr) { window->setVisible (true); window->toFront (true); juce::Process::makeForegroundProcess(); }
                }
                else if (window != nullptr) { window->setVisible (false); juce::Process::setDockIconVisible (false); }
                send ("ok");
            }
            else if (cmd == "sidechain" && plugin != nullptr)
            {
                if (auto* b = plugin->getBus (true, 1)) b->enable (lines[1] == "1");
                plugin->setRateAndBufferSizeDetails (rate, block); plugin->prepareToPlay (rate, block);
                send ("ok\n" + juce::String (plugin->getLatencySamples()) + "\n" + juce::String (plugin->getTotalNumInputChannels()));
            }
            else if (cmd == "debuglat" && plugin != nullptr) plugin->setLatencySamples (lines[1].getIntValue());          // for tests
            else if (cmd == "crash") { std::abort(); }                       // for tests: a plug-in that takes the process down
            else if (cmd == "stall") { stallMs = lines[1].getIntValue(); }                  // for tests: the audio thread becomes too slow
            else if (cmd == "hang") { for (;;) std::this_thread::sleep_for (std::chrono::seconds (1)); }
            else if (cmd == "quit") { juce::Process::terminate(); }
        }

        void audioLoop (juce::Thread& t)
        {
            std::uint32_t last = 0;
            juce::MidiBuffer midi;
            while (! t.threadShouldExit())
            {
                sem_wait (sem);
                if (t.threadShouldExit()) break;
                if (const int st = stallMs.load()) std::this_thread::sleep_for (std::chrono::milliseconds (st));
                const std::uint32_t r = shm->req.load (std::memory_order_acquire);
                if (r == last || plugin == nullptr) continue;
                const int n = juce::jlimit (1, maxBlock, (int) shm->numSamples);
                const int chIn = juce::jlimit (0, maxChannels, (int) shm->numChannels);
                const int need = juce::jmax (1, juce::jmax (chIn, juce::jmax (plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels())));
                for (int i = 0; i < shm->paramCount; ++i)
                {
                    const auto v = shm->paramVersion[i].load (std::memory_order_acquire);
                    if (v != seenVersion[(size_t) i])
                    {
                        seenVersion[(size_t) i] = v;
                        const float val = shm->paramValue[i];
                        lastKnown[(size_t) i] = val;
                        if (i < plugin->getParameters().size()) plugin->getParameters()[i]->setValue (val);
                    }
                }
                juce::AudioBuffer<float> work (juce::jmin (need, maxChannels), n);
                for (int c = 0; c < work.getNumChannels(); ++c)
                    if (c < chIn) std::memcpy (work.getWritePointer (c), shm->audio[c], sizeof (float) * (size_t) n); else work.clear (c, 0, n);
                midi.clear();
                for (int off = 0; off + 8 <= shm->midiSize;)
                {
                    std::int32_t pos, size; std::memcpy (&pos, shm->midi + off, 4); std::memcpy (&size, shm->midi + off + 4, 4);
                    if (size <= 0 || off + 8 + size > shm->midiSize) break;
                    midi.addEvent (shm->midi + off + 8, size, juce::jlimit (0, n - 1, (int) pos));
                    off += 8 + ((size + 3) & ~3);
                }
                plugin->processBlock (work, midi);
                {
                    int off = 0;
                    for (auto meta : midi)
                    {
                        const int size = meta.numBytes;
                        if (off + 8 + ((size + 3) & ~3) > 8192) break;
                        const std::int32_t pos = meta.samplePosition, sz = size;
                        std::memcpy (shm->midiOut + off, &pos, 4); std::memcpy (shm->midiOut + off + 4, &sz, 4); std::memcpy (shm->midiOut + off + 8, meta.data, (size_t) size);
                        off += 8 + ((size + 3) & ~3);
                    }
                    shm->midiOutSize = off;
                }
                for (int c = 0; c < juce::jmin (chIn, work.getNumChannels()); ++c) std::memcpy (shm->audio[c], work.getReadPointer (c), sizeof (float) * (size_t) n);
                last = r;
                shm->done.store (r, std::memory_order_release);
            }
        }
    };

    /** The app's side of one helper process: starts it, talks to it, shares audio with it and brings it back if it dies. */
    class HostLink : private juce::Timer
    {
    public:
        struct ParamInfo { juce::String name; bool automatable = true; float def = 0, value = 0; };
        struct Info { int nIn = 2, nOut = 2, latency = 0; bool midi = false, editor = false, auxIn = false, midiOut = false; double tail = 0; juce::String name; std::vector<ParamInfo> params; };

        std::function<void (const juce::String& plugin, bool restarted)> onCrash;     // message thread
        std::function<void (int index, float value)> onParam;                            // message thread: the plug-in's own window moved a control
        std::function<void (int latency)> onLatency;
        std::atomic<bool> ready { false }, failed { false };
        std::atomic<int> restarts { 0 };
        Info info;

        HostLink (juce::String description, double sampleRate, int blockSize) : desc (std::move (description)), rate (sampleRate), block (blockSize), coord (*this)
        {
            static std::atomic<int> counter { 0 };
            const int n = counter.fetch_add (1);
            shmName = "/odh" + juce::String ((int) getpid()) + "_" + juce::String (n);
            semName = "/odhs" + juce::String ((int) getpid()) + "_" + juce::String (n);
        }
        ~HostLink() override { close(); }

        /** Starts the helper and loads the plug-in; blocks the message thread (while still serving it) until done. Returns an error or an empty string. */
        juce::String start()
        {
            shm_unlink (shmName.toRawUTF8()); sem_unlink (semName.toRawUTF8());
            int fd = shm_open (shmName.toRawUTF8(), O_CREAT | O_EXCL | O_RDWR, 0600);
            if (fd < 0) return "shared memory could not be created";
            if (ftruncate (fd, (off_t) sizeof (Shared)) != 0) { close_fd (fd); return "shared memory could not be sized"; }
            void* p = mmap (nullptr, sizeof (Shared), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
            close_fd (fd);
            if (p == MAP_FAILED) return "shared memory could not be mapped";
            shm = static_cast<Shared*> (p);
            new (shm) Shared();
            for (auto& v : shm->paramVersion) v.store (0);
            sem = sem_open (semName.toRawUTF8(), O_CREAT | O_EXCL, 0600, 0);
            if (sem == SEM_FAILED) { sem = nullptr; return "a semaphore could not be created"; }
            return launch();
        }

        void pushParam (int index, float v)
        {
            if (shm == nullptr || index < 0 || index >= maxParams) return;
            shm->paramValue[index] = v;
            shm->paramVersion[index].fetch_add (1, std::memory_order_release);
        }

        /** Audio thread. Returns true if the plug-in's output is in the buffer. */
        bool process (juce::AudioBuffer<float>& buf, const juce::MidiBuffer& midi, juce::AudioPlayHead* ph, bool offline, double sr)
        {
            if (! ready.load (std::memory_order_acquire) || shm == nullptr) return false;
            const int n = buf.getNumSamples(), chs = juce::jmin (maxChannels, buf.getNumChannels());
            if (n > maxBlock || n < 1) return false;
            if (outstanding)                                         // the helper was late with the last block: wait until it catches up
            {
                if (shm->done.load (std::memory_order_acquire) != seq) { noteMiss (offline); return false; }
                outstanding = false;
            }
            for (int c = 0; c < chs; ++c) std::memcpy (shm->audio[c], buf.getReadPointer (c), sizeof (float) * (size_t) n);
            shm->numSamples = n; shm->numChannels = chs;
            int off = 0;
            for (auto meta : midi)
            {
                const int size = meta.numBytes;
                if (off + 8 + ((size + 3) & ~3) > midiBytes) break;
                const std::int32_t pos = meta.samplePosition, sz = size;
                std::memcpy (shm->midi + off, &pos, 4); std::memcpy (shm->midi + off + 4, &sz, 4); std::memcpy (shm->midi + off + 8, meta.data, (size_t) size);
                off += 8 + ((size + 3) & ~3);
            }
            shm->midiSize = off;
            if (ph != nullptr)
                if (auto pos = ph->getPosition())
                {
                    shm->bpm = pos->getBpm().orFallback (120.0); shm->ppq = pos->getPpqPosition().orFallback (0.0); shm->playing = pos->getIsPlaying() ? 1 : 0; shm->timeSec = pos->getTimeInSeconds().orFallback (0.0);
                    if (auto ts = pos->getTimeSignature()) { shm->numerator = ts->numerator; shm->denominator = ts->denominator; }
                }
            seq++;
            shm->req.store (seq, std::memory_order_release);
            sem_post (sem);
            const double budgetUs = offline ? 5.0e6 : juce::jlimit (2000.0, 40000.0, n / juce::jmax (8000.0, sr) * 1.0e6 * 0.8);
            const auto t0 = std::chrono::steady_clock::now();
            int spins = 0;
            while (shm->done.load (std::memory_order_acquire) != seq)
            {
                if (++spins > 64) std::this_thread::yield();
                if (std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - t0).count() > budgetUs) { outstanding = true; noteMiss (offline); return false; }
            }
            misses = 0;
            for (int c = 0; c < chs; ++c) std::memcpy (buf.getWritePointer (c), shm->audio[c], sizeof (float) * (size_t) n);
            return true;
        }

        /** Audio thread, after process(): the MIDI the plug-in produced replaces the buffer's contents. */
        void readMidiOut (juce::MidiBuffer& midi, int numSamples) const
        {
            if (shm == nullptr) return;
            midi.clear();
            for (int off = 0; off + 8 <= shm->midiOutSize;)
            {
                std::int32_t pos, size; std::memcpy (&pos, shm->midiOut + off, 4); std::memcpy (&size, shm->midiOut + off + 4, 4);
                if (size <= 0 || off + 8 + size > shm->midiOutSize) break;
                midi.addEvent (shm->midiOut + off + 8, size, juce::jlimit (0, juce::jmax (0, numSamples - 1), (int) pos));
                off += 8 + ((size + 3) & ~3);
            }
        }
        /** Message thread: ask the helper something and wait for the answer, serving the message loop meanwhile. */
        bool request (const juce::String& msg, juce::String& reply, int timeoutMs = 8000)
        {
            if (! juce::MessageManager::getInstance()->isThisTheMessageThread()) return false;
            gotReply = false; replyText.clear();
            const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
            while (! coord.sendMessageToWorker (juce::MemoryBlock (msg.toRawUTF8(), msg.getNumBytesAsUTF8())))      // the helper may still be connecting
            {
                if (lostFlag || juce::Time::getMillisecondCounter() > end) return false;
                juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
            }
            while (! gotReply && ! lostFlag && juce::Time::getMillisecondCounter() < end) juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
            if (! gotReply) return false;
            reply = replyText;
            return true;
        }
        bool send (const juce::String& msg) { return coord.sendMessageToWorker (juce::MemoryBlock (msg.toRawUTF8(), msg.getNumBytesAsUTF8())); }

        void saveState (const juce::String& b64State) { lastState = b64State; }
        juce::String savedState() const { return lastState; }
        void killHelper() { coord.killWorkerProcess(); }
        void close()
        {
            stopTimer();
            stopping = true; ready = false;
            if (coord_running) { send ("quit"); coord.killWorkerProcess(); coord_running = false; }
            if (shm != nullptr) { munmap (shm, sizeof (Shared)); shm = nullptr; }
            if (sem != nullptr) { sem_close (sem); sem_unlink (semName.toRawUTF8()); sem = nullptr; }
            shm_unlink (shmName.toRawUTF8());
        }

    private:
        struct Coord : juce::ChildProcessCoordinator
        {
            explicit Coord (HostLink& c) : owner (c) {}
            void handleMessageFromWorker (const juce::MemoryBlock& mb) override { owner.gotMessage (mb.toString()); }
            void handleConnectionLost() override { owner.lost(); }
            HostLink& owner;
        };

        juce::String desc; double rate; int block;
        Coord coord;
        juce::String shmName, semName;
        Shared* shm = nullptr; sem_t* sem = nullptr;
        std::uint32_t seq = 0;                 // audio thread only
        bool outstanding = false;
        int misses = 0;
        std::atomic<bool> gotReply { false }, lostFlag { false }, stopping { false }, hangReported { false };
        bool coord_running = false;
        juce::String replyText, lastState;
        std::vector<double> crashTimes;
        bool restarting = false;
        std::atomic<bool> starting { false };
        double lastLaunchMs = 0;

        static void close_fd (int fd) { ::close (fd); }

        juce::String launch()
        {
            starting = true; lostFlag = false; stopping = false;
            struct Done { HostLink& l; ~Done() { l.starting = false; l.lastLaunchMs = juce::Time::getMillisecondCounterHiRes(); } } done { *this };
            shm->req.store (0); shm->done.store (0); seq = 0; outstanding = false; misses = 0; hangReported = false;
            coord_running = coord.launchWorkerProcess (juce::File::getSpecialLocation (juce::File::currentExecutableFile), uid, 0, 0);
            if (! coord_running) return "the helper process could not be started";
            juce::String reply;
            const juce::String msg = "load\n" + shmName + "\n" + semName + "\n" + juce::String (rate, 3) + "\n" + juce::String (block) + "\n" + desc.replace ("\n", " ");
            if (! request (msg, reply, 60000)) { coord.killWorkerProcess(); coord_running = false; return "the helper process did not answer"; }
            auto lines = juce::StringArray::fromLines (reply);
            if (lines[0] == "error") { coord.killWorkerProcess(); coord_running = false; return lines[1]; }
            if (lines[0] != "loaded") { coord.killWorkerProcess(); coord_running = false; return "unexpected answer from the helper"; }
            auto nums = juce::StringArray::fromTokens (lines[1], " ", "");
            info.nIn = nums[0].getIntValue(); info.nOut = nums[1].getIntValue(); info.latency = nums[2].getIntValue(); info.midi = nums[3].getIntValue() != 0; info.editor = nums[4].getIntValue() != 0; info.tail = nums[5].getDoubleValue(); info.auxIn = nums[6].getIntValue() != 0; info.midiOut = nums[7].getIntValue() != 0;
            info.name = lines[2];
            info.params.clear();
            const int np = lines[3].getIntValue();
            for (int i = 0; i < np; ++i)
            {
                auto f = juce::StringArray::fromTokens (lines[4 + i], "|", "");
                ParamInfo pi; pi.name = f[0]; pi.automatable = f[1].getIntValue() != 0; pi.def = f[2].getFloatValue(); pi.value = f[3].getFloatValue();
                info.params.push_back (pi);
            }
            ready = true;
            return {};
        }

        void gotMessage (const juce::String& s)
        {
            if (s.startsWith ("pv"))
            {
                auto lines = juce::StringArray::fromLines (s);
                for (int i = 1; i < lines.size(); ++i) { auto t = juce::StringArray::fromTokens (lines[i], " ", ""); if (t.size() == 2 && onParam) onParam (t[0].getIntValue(), t[1].getFloatValue()); }
                return;
            }
            if (s.startsWith ("edclosed")) return;
            if (s.startsWith ("key\n"))                                  // a key the plug-in's own window did not use
            {
                auto t = juce::StringArray::fromLines (s);
                if (t.size() >= 4 && PluginKeys::handler) PluginKeys::handler (juce::KeyPress (t[1].getIntValue(), juce::ModifierKeys (t[2].getIntValue()), (juce::juce_wchar) t[3].getIntValue()));
                return;
            }
            if (s.startsWith ("lat\n")) { if (onLatency) onLatency (s.fromFirstOccurrenceOf ("\n", false, false).getIntValue()); return; }
            replyText = s; gotReply = true;
        }
        void lost()
        {
            const double nowMs = juce::Time::getMillisecondCounterHiRes();
            if (starting || restarting || nowMs - lastLaunchMs < 700.0) { if (! starting) lostFlag = lostFlag.load(); return; }      // a leftover notice from the connection that was just replaced
            lostFlag = true;
            if (stopping) return;
            ready = false;
            const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
            std::erase_if (crashTimes, [now] (double t) { return now - t > 60.0; });
            crashTimes.push_back (now);
            const auto who = info.name;
            if (crashTimes.size() > 2) { failed = true; if (onCrash) onCrash (who, false); return; }       // it keeps dying: leave it off
            if (restarting) return;
            restarting = true;
            juce::MessageManager::callAsync ([this, who, alive = std::weak_ptr<int> (aliveToken)]
            {
                if (alive.expired()) return;
                restarting = false;
                if (stopping) return;
                const auto err = launch();
                if (err.isEmpty())
                {
                    if (lastState.isNotEmpty()) { juce::String r; request ("setstate\n" + lastState, r, 20000); }
                    restarts.fetch_add (1);
                    if (onCrash) onCrash (who, true);
                }
                else { failed = true; if (onCrash) onCrash (who, false); }
            });
        }
        void noteMiss (bool offline)
        {
            if (++misses > (offline ? 3 : 250) && ! hangReported.exchange (true))
            {
                ready = false;                                              // it is stuck: kill it, which brings the restart path in
                juce::MessageManager::callAsync ([this, alive = std::weak_ptr<int> (aliveToken)] { if (! alive.expired()) coord.killWorkerProcess(); });
            }
        }
        void timerCallback() override {}
        std::shared_ptr<int> aliveToken = std::make_shared<int> (0);
    public:
        /** For tests: makes the helper crash or hang. */
        void debugCommand (const juce::String& c) { send (c); }
        juce::String debugName() const { return shmName; }
    };
}

/** What the rest of the program sees: an ordinary plug-in whose work happens in a helper process. */
class RemotePluginProxy : public juce::AudioPluginInstance
{
public:
    /** Starts a helper and loads the plug-in in it (an XML plug-in description, or "builtin:Name"). Blocks the message thread while it loads. */
    static std::unique_ptr<RemotePluginProxy> create (const juce::PluginDescription& d, const juce::String& descText, double rate, int block, juce::String& error)
    {
        auto c = std::make_shared<HostIPC::HostLink> (descText, rate, block);
        error = c->start();
        if (error.isNotEmpty()) return nullptr;
        return std::unique_ptr<RemotePluginProxy> (new RemotePluginProxy (d, std::move (c), rate, block));
    }
    ~RemotePluginProxy() override { conn->onParam = nullptr; conn->onCrash = nullptr; conn->onLatency = nullptr; conn->close(); }

    std::function<void (const juce::String& plugin, bool restarted)> onCrash;       // set by the engine; called on the message thread
    HostIPC::HostLink& connection() { return *conn; }
    bool isFailed() const { return conn->failed.load(); }
    int restartCount() const { return conn->restarts.load(); }

    const juce::String getName() const override { return pluginName; }
    void fillInPluginDescription (juce::PluginDescription& d) const override { d = desc; }
    void prepareToPlay (double sr, int blockSize) override
    {
        if (std::abs (sr - rate) > 0.5 || blockSize != block) { rate = sr; block = blockSize; juce::String r; if (conn->request ("prepare\n" + juce::String (sr, 3) + "\n" + juce::String (blockSize), r)) updateLatency (r); }
    }
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer& midi) override
    {
        const juce::ScopedNoDenormals nd;
        // a failed or late block leaves the buffer as it is: effects pass the sound through, instruments are silent
        if (conn->process (buf, midi, getPlayHead(), isNonRealtime(), rate) && producesMid) conn->readMidiOut (midi, buf.getNumSamples());
    }
    double getTailLengthSeconds() const override { return tail; }
    bool acceptsMidi() const override { return midiIn; }
    bool producesMidi() const override { return producesMid; }
    bool hasEditor() const override { return editor; }
    /** The helper is told when the side-chain input is switched on or off, so that the plug-in gets the extra channels. */
    void processorLayoutsChanged() override
    {
        if (! conn->info.auxIn || ! conn->ready.load()) return;
        const bool on = getBusCount (true) > 1 && getBus (true, 1) != nullptr && getBus (true, 1)->isEnabled();
        juce::String r; if (conn->request ("sidechain\n" + juce::String (on ? 1 : 0), r)) updateLatency (r);
    }
    std::function<void()> onLatencyChanged;
    juce::AudioProcessorEditor* createEditor() override;
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& mb) override
    {
        juce::String r;
        if (conn->ready.load() && conn->request ("getstate", r) && r.startsWith ("state\n")) conn->saveState (r.fromFirstOccurrenceOf ("\n", false, false));
        HostIPC::unb64 (conn->savedState(), mb);
    }
    void setStateInformation (const void* data, int size) override
    {
        const auto s = HostIPC::b64 (data, (size_t) size);
        conn->saveState (s);
        juce::String r;
        if (conn->ready.load() && conn->request ("setstate\n" + s, r, 20000)) updateLatency (r);
        for (auto* p : getParameters()) if (auto* rp = dynamic_cast<RemoteParam*> (p)) rp->refreshFromHost (conn.get());
    }
    /** Shows or hides the plug-in's own window, which belongs to the helper process. */
    void showRemoteEditor (bool show) { juce::String r; conn->request ("editor\n" + juce::String (show ? 1 : 0), r, 8000); }

    struct RemoteParam : juce::AudioProcessorParameter
    {
        RemoteParam (HostIPC::HostLink* c, int i, const HostIPC::HostLink::ParamInfo& pi) : conn (c), index (i), name (pi.name), isAuto (pi.automatable), def (pi.def) { value.store (pi.value); }
        float getValue() const override { return value.load (std::memory_order_relaxed); }
        void setValue (float v) override { value.store (v, std::memory_order_relaxed); conn->pushParam (index, v); }
        float getDefaultValue() const override { return def; }
        juce::String getName (int len) const override { return name.substring (0, len); }
        juce::String getLabel() const override { return {}; }
        juce::String getText (float v, int) const override { return juce::String (v, 2); }
        float getValueForText (const juce::String& t) const override { return t.getFloatValue(); }
        bool isAutomatable() const override { return isAuto; }
        void fromHost (float v) { value.store (v, std::memory_order_relaxed); sendValueChangedMessageToListeners (v); }
        void refreshFromHost (HostIPC::HostLink*) {}
        HostIPC::HostLink* conn; int index; juce::String name; bool isAuto; float def; std::atomic<float> value { 0 };
    };

private:
    RemotePluginProxy (const juce::PluginDescription& d, std::shared_ptr<HostIPC::HostLink> c, double sr, int blockSize)
        : juce::AudioPluginInstance (makeBuses (c->info)), desc (d), conn (std::move (c)), rate (sr), block (blockSize)
    {
        pluginName = conn->info.name.isNotEmpty() ? conn->info.name : d.name;
        midiIn = conn->info.midi; editor = conn->info.editor; tail = conn->info.tail; producesMid = conn->info.midiOut;
        setLatencySamples (conn->info.latency);
        for (size_t i = 0; i < conn->info.params.size(); ++i) juce::AudioProcessor::addParameter (new RemoteParam (conn.get(), (int) i, conn->info.params[i]));
        conn->onLatency = [this] (int l) { if (l != getLatencySamples()) { setLatencySamples (l); if (onLatencyChanged) onLatencyChanged(); } };
        conn->onParam = [this] (int i, float v) { if (i >= 0 && i < getParameters().size()) if (auto* rp = dynamic_cast<RemoteParam*> (getParameters()[i])) rp->fromHost (v); };
        conn->onCrash = [this] (const juce::String& who, bool restarted) { if (onCrash) onCrash (who, restarted); };
    }
    static BusesProperties makeBuses (const HostIPC::HostLink::Info& i)
    {
        auto set = [] (int n) { return n <= 1 ? juce::AudioChannelSet::mono() : (n == 2 ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::discreteChannels (juce::jmin (HostIPC::maxChannels, n))); };
        BusesProperties b;
        if (i.nIn > 0) b = b.withInput ("In", set (i.auxIn ? juce::jmin (2, i.nIn) : i.nIn));
        if (i.auxIn) b = b.withInput ("Sidechain", juce::AudioChannelSet::stereo(), false);
        if (i.nOut > 0) b = b.withOutput ("Out", set (i.nOut));
        return b;
    }
    void updateLatency (const juce::String& reply)
    {
        auto l = juce::StringArray::fromLines (reply);
        if (l.size() > 1) { const int lat = l[1].getIntValue(); if (lat != getLatencySamples()) setLatencySamples (lat); }
    }

    juce::PluginDescription desc;
    std::shared_ptr<HostIPC::HostLink> conn;
    double rate; int block;
    juce::String pluginName;
    bool midiIn = false, editor = false, producesMid = false; double tail = 0;
};

/** What a plug-in in its own process shows in the app's window: a note and a button for the helper's window. */
class RemoteEditor : public juce::AudioProcessorEditor
{
public:
    explicit RemoteEditor (RemotePluginProxy& p) : juce::AudioProcessorEditor (p), proxy (p)
    {
        setSize (360, 110);
        label.setText (p.getName() + " runs in its own process, so a crash cannot take the project down.", juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centred); label.setMinimumHorizontalScale (1.0f);
        addAndMakeVisible (label); addAndMakeVisible (show);
        show.onClick = [this] { proxy.showRemoteEditor (true); };
    }
    void resized() override { auto r = getLocalBounds().reduced (12); label.setBounds (r.removeFromTop (50)); show.setBounds (r.withSizeKeepingCentre (200, 28)); }
private:
    RemotePluginProxy& proxy;
    juce::Label label; juce::TextButton show { "Show Plug-in Window" };
};
inline juce::AudioProcessorEditor* RemotePluginProxy::createEditor() { return new RemoteEditor (*this); }
