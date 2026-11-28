#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <vector>
#include <memory>

// Audio media. Small files are decoded into memory. Large files are streamed: they are cut into blocks
// that a background thread loads ahead of the playhead and drops when they have not been used for a while,
// so a long multitrack session needs a bounded amount of memory.

class StreamLoader;

struct AudioData
{
    double sr = 44100;
    int channels = 1;
    juce::int64 length = 0;                 // frames
    juce::AudioBuffer<float> buf;           // decoded audio of small files
    std::vector<float> peaks;               // largest absolute value per `peakStep` frames (valid once peaksReady)
    std::atomic<bool> peaksReady { false };
    static constexpr int peakStep = 256;

    struct Stream;
    std::unique_ptr<Stream> stream;         // set for large files

    AudioData();
    ~AudioData();
    bool streamed() const { return stream != nullptr; }
    double seconds() const { return sr > 0 ? (double) length / sr : 0.0; }

    /** Copies frames [start, start + count) of one channel into dst. Frames outside the file read as silence, and so do frames of a
        streamed file that have not been loaded yet (they are requested, so the next block finds them). Safe on the audio thread. */
    void copyRange (int channel, juce::int64 start, int count, float* dst) const;
};

struct AudioData::Stream
{
    static constexpr int blockFrames = 32768;
    struct Block { std::vector<float> data; };       // channels * blockFrames, one channel after the other

    Stream (std::unique_ptr<juce::AudioFormatReader> r, int chs, juce::int64 len, StreamLoader& l, const std::atomic<juce::uint64>& epochCounter);
    ~Stream();

    void copy (int ch, juce::int64 start, int count, float* dst);
    /** Loader thread: loads the blocks that were asked for. Returns true if it did any work. */
    bool service (int maxBlocks);
    void want (int b) { wanted[(size_t) b].store (1, std::memory_order_relaxed); hasWanted.store (true, std::memory_order_release); }
    /** Message thread: asks for the blocks that cover a stretch of the file. */
    void request (juce::int64 start, juce::int64 frames)
    {
        if (start >= length || frames <= 0) return;
        const juce::int64 a = juce::jmax<juce::int64> (0, start), b = juce::jmin (length - 1, start + frames);
        for (juce::int64 blk = a / blockFrames; blk <= b / blockFrames; ++blk) if (blocks[(size_t) blk].load() == nullptr) want ((int) blk);
    }
    size_t evict (juce::uint64 olderThan, size_t bytesWanted);
    void loadNow (int b);

    int channels; juce::int64 length; int numBlocks;
    std::unique_ptr<juce::AudioFormatReader> reader;
    juce::CriticalSection readerLock;
    std::vector<std::atomic<Block*>> blocks;
    std::vector<std::atomic<juce::uint64>> touched;
    std::vector<std::atomic<std::uint8_t>> wanted;
    std::atomic<bool> hasWanted { false };
    std::atomic<bool> synchronous { false };         // true while rendering offline: missing blocks are loaded on the spot
    StreamLoader& loader;
    const std::atomic<juce::uint64>& epoch;
};

class StreamLoader : public juce::Thread
{
public:
    StreamLoader() : juce::Thread ("Audio streaming") { startThread (juce::Thread::Priority::high); }
    ~StreamLoader() override { stopThread (3000); }

    void add (AudioData::Stream* s) { const juce::ScopedLock sl (lock); streams.push_back (s); }
    void remove (AudioData::Stream* s)
    {
        const juce::ScopedLock sl (lock);          // waits until the loader is not in the middle of this stream
        streams.erase (std::remove (streams.begin(), streams.end(), s), streams.end());
    }
    void addBytes (long long n) { resident.fetch_add (n); }
    std::atomic<long long> resident { 0 };
    size_t budgetBytes = (size_t) 768 * 1024 * 1024;
    void setSynchronous (bool on) { const juce::ScopedLock sl (lock); for (auto* s : streams) s->synchronous.store (on); sync = on; }
    bool sync = false;
    size_t residentBytes() const { return (size_t) juce::jmax<long long> (0, resident.load()); }
    int numStreams() const { const juce::ScopedLock sl (lock); return (int) streams.size(); }

private:
    mutable juce::CriticalSection lock;
    std::vector<AudioData::Stream*> streams;

    void run() override
    {
        while (! threadShouldExit())
        {
            bool did = false;
            {
                const juce::ScopedLock sl (lock);
                for (auto* s : streams) did |= s->service (4);
                if ((size_t) juce::jmax<long long> (0, resident.load()) > budgetBytes && ! streams.empty())
                {
                    // drop what has not been played for a long time, oldest first
                    const auto now = streams.front()->epoch.load();
                    const size_t target = budgetBytes * 3 / 4;
                    for (juce::uint64 age : { (juce::uint64) 20000, (juce::uint64) 6000, (juce::uint64) 3000 })
                    {
                        if (now < age) continue;
                        for (auto* s : streams) { s->evict (now - age, 0); if ((size_t) juce::jmax<long long> (0, resident.load()) <= target) break; }
                        if ((size_t) juce::jmax<long long> (0, resident.load()) <= target) break;
                    }
                }
            }
            if (! did) wait (2);
        }
    }
};

inline AudioData::AudioData() = default;
inline AudioData::~AudioData() = default;

inline AudioData::Stream::Stream (std::unique_ptr<juce::AudioFormatReader> r, int chs, juce::int64 len, StreamLoader& l, const std::atomic<juce::uint64>& epochCounter)
    : channels (chs), length (len), numBlocks ((int) ((len + blockFrames - 1) / blockFrames)), reader (std::move (r)),
      blocks ((size_t) numBlocks), touched ((size_t) numBlocks), wanted ((size_t) numBlocks), loader (l), epoch (epochCounter)
{
    for (auto& b : blocks) b.store (nullptr);
    for (auto& t : touched) t.store (0);
    for (auto& w : wanted) w.store (0);
    loader.add (this);
}

inline AudioData::Stream::~Stream()
{
    loader.remove (this);
    for (auto& b : blocks) if (auto* p = b.load()) { loader.addBytes (-(long long) (p->data.size() * sizeof (float))); delete p; }
}

inline void AudioData::Stream::loadNow (int b)
{
    const juce::ScopedLock sl (readerLock);
    if (blocks[(size_t) b].load() != nullptr) return;
    auto* blk = new Block();
    blk->data.assign ((size_t) channels * blockFrames, 0.0f);
    float* chans[2] = { blk->data.data(), channels > 1 ? blk->data.data() + blockFrames : nullptr };
    const juce::int64 start = (juce::int64) b * blockFrames;
    const int n = (int) juce::jmin<juce::int64> (blockFrames, length - start);
    reader->read (chans, channels, start, n);
    loader.addBytes ((long long) (blk->data.size() * sizeof (float)));
    blocks[(size_t) b].store (blk, std::memory_order_release);
}

inline bool AudioData::Stream::service (int maxBlocks)
{
    if (! hasWanted.load (std::memory_order_acquire)) return false;
    hasWanted.store (false, std::memory_order_relaxed);
    int did = 0;
    for (int b = 0; b < numBlocks; ++b)
    {
        if (wanted[(size_t) b].load (std::memory_order_relaxed) == 0) continue;
        if (did >= maxBlocks) { hasWanted.store (true, std::memory_order_relaxed); return true; }   // more waiting: come back
        wanted[(size_t) b].store (0, std::memory_order_relaxed);
        if (blocks[(size_t) b].load() == nullptr) { loadNow (b); ++did; }
    }
    return did > 0;
}

inline size_t AudioData::Stream::evict (juce::uint64 olderThan, size_t)
{
    size_t freed = 0;
    for (int b = 0; b < numBlocks; ++b)
    {
        auto* p = blocks[(size_t) b].load();
        if (p != nullptr && touched[(size_t) b].load (std::memory_order_relaxed) < olderThan)
        {
            blocks[(size_t) b].store (nullptr, std::memory_order_release);
            freed += p->data.size() * sizeof (float);
            loader.addBytes (-(long long) (p->data.size() * sizeof (float)));
            delete p;
        }
    }
    return freed;
}

inline void AudioData::Stream::copy (int ch, juce::int64 start, int count, float* dst)
{
    int done = 0;
    while (done < count)
    {
        const juce::int64 pos = start + done;
        if (pos < 0) { const int n = (int) juce::jmin<juce::int64> (count - done, -pos); juce::FloatVectorOperations::clear (dst + done, n); done += n; continue; }
        if (pos >= length) { juce::FloatVectorOperations::clear (dst + done, count - done); return; }
        const int b = (int) (pos / blockFrames), off = (int) (pos % blockFrames);
        const int n = (int) juce::jmin<juce::int64> ((juce::int64) (count - done), juce::jmin<juce::int64> (blockFrames - off, length - pos));
        auto* blk = blocks[(size_t) b].load (std::memory_order_acquire);
        if (blk == nullptr && synchronous.load (std::memory_order_relaxed)) { loadNow (b); blk = blocks[(size_t) b].load (std::memory_order_acquire); }
        if (blk != nullptr)
        {
            juce::FloatVectorOperations::copy (dst + done, blk->data.data() + (size_t) ch * blockFrames + off, n);
            touched[(size_t) b].store (epoch.load (std::memory_order_relaxed), std::memory_order_relaxed);
        }
        else juce::FloatVectorOperations::clear (dst + done, n), want (b);
        for (int k = 1; k <= 3 && b + k < numBlocks; ++k)        // read ahead
            if (blocks[(size_t) (b + k)].load (std::memory_order_relaxed) == nullptr) want (b + k);
        done += n;
    }
}

inline void AudioData::copyRange (int channel, juce::int64 start, int count, float* dst) const
{
    if (count <= 0) return;
    const int ch = juce::jlimit (0, juce::jmax (0, channels - 1), channel);
    if (stream != nullptr) { stream->copy (ch, start, count, dst); return; }
    const float* src = buf.getReadPointer (ch);
    for (int done = 0; done < count;)
    {
        const juce::int64 pos = start + done;
        if (pos < 0) { const int n = (int) juce::jmin<juce::int64> (count - done, -pos); juce::FloatVectorOperations::clear (dst + done, n); done += n; continue; }
        if (pos >= length) { juce::FloatVectorOperations::clear (dst + done, count - done); return; }
        const int n = (int) juce::jmin<juce::int64> (count - done, length - pos);
        juce::FloatVectorOperations::copy (dst + done, src + pos, n);
        done += n;
    }
}
