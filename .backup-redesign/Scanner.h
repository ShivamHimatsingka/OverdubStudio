#pragma once
#include <juce_audio_utils/juce_audio_utils.h>

// Plug-ins are scanned in a separate helper process (this same executable, started with a
// special argument). If a plug-in hangs or crashes while being scanned, only the helper is
// affected: the app times out, skips that plug-in and carries on.

namespace ScanIPC { inline const char* const uid = "overdubscan"; constexpr int timeoutMs = 20000; }

/** Runs inside the helper process. */
class ScanWorker : public juce::ChildProcessWorker, private juce::AsyncUpdater
{
public:
    ScanWorker() { juce::addDefaultFormatsToManager (formats); }
    ~ScanWorker() override { cancelPendingUpdate(); }

    void handleMessageFromCoordinator (const juce::MemoryBlock& mb) override
    {
        {
            const juce::ScopedLock sl (lock);
            pending.add (mb.toString());
        }
        triggerAsyncUpdate();
    }
    // Exit at once, even if a plug-in has the main thread stuck.
    void handleConnectionLost() override { juce::Process::terminate(); }

private:
    juce::AudioPluginFormatManager formats;
    juce::CriticalSection lock;
    juce::StringArray pending;

    void handleAsyncUpdate() override
    {
        for (;;)
        {
            juce::String req;
            {
                const juce::ScopedLock sl (lock);
                if (pending.isEmpty()) return;
                req = pending[0]; pending.remove (0);
            }
            const auto formatName = req.upToFirstOccurrenceOf ("\n", false, false);
            const auto identifier = req.fromFirstOccurrenceOf ("\n", false, false);
            juce::XmlElement xml ("LIST");
            for (auto* f : formats.getFormats())
                if (f->getName() == formatName)
                {
                    juce::OwnedArray<juce::PluginDescription> found;
                    f->findAllTypesForFile (found, identifier);
                    for (auto* d : found) xml.addChildElement (d->createXml().release());
                }
            const auto text = xml.toString();
            sendMessageToCoordinator (juce::MemoryBlock (text.toRawUTF8(), text.getNumBytesAsUTF8()));
        }
    }
};

/** Runs inside the app: hands each plug-in to the helper and waits for the answer. */
class OutOfProcessScanner : public juce::KnownPluginList::CustomScanner, private juce::ChildProcessCoordinator
{
public:
    ~OutOfProcessScanner() override { abort(); }

    void abort()
    {
        aborted = true;
        reply.signal();
        stopWorker();
    }

    bool findPluginTypesFor (juce::AudioPluginFormat& format, juce::OwnedArray<juce::PluginDescription>& result,
                             const juce::String& fileOrIdentifier) override
    {
        if (aborted) return false;
        if (! running)
        {
            running = launchWorkerProcess (juce::File::getSpecialLocation (juce::File::currentExecutableFile), ScanIPC::uid, 0, 0);
            if (! running) return false;
        }
        reply.reset();
        {
            const juce::ScopedLock sl (lock);
            response.clear(); lost = false;
        }
        const juce::String req = format.getName() + "\n" + fileOrIdentifier;
        if (! sendMessageToWorker (juce::MemoryBlock (req.toRawUTF8(), req.getNumBytesAsUTF8()))) { stopWorker(); return false; }
        const bool answered = reply.wait (ScanIPC::timeoutMs);
        juce::String text;
        {
            const juce::ScopedLock sl (lock);
            text = response;
            if (! answered || lost || aborted) text.clear();
        }
        if (text.isEmpty()) { stopWorker(); return false; }
        if (auto xml = juce::parseXML (text))
            for (auto* e : xml->getChildIterator())
            {
                auto d = std::make_unique<juce::PluginDescription>();
                if (d->loadFromXml (*e)) result.add (d.release());
            }
        return true;
    }

    void scanFinished() override { stopWorker(); }

private:
    juce::CriticalSection lock;
    juce::String response;
    juce::WaitableEvent reply;
    std::atomic<bool> running { false }, lost { false }, aborted { false };

    void stopWorker() { if (running.exchange (false)) killWorkerProcess(); }
    void handleMessageFromWorker (const juce::MemoryBlock& mb) override
    {
        {
            const juce::ScopedLock sl (lock);
            response = mb.toString();
        }
        reply.signal();
    }
    void handleConnectionLost() override { lost = true; reply.signal(); }
};
