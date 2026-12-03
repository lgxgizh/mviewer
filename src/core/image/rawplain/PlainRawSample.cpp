#include "core/image/rawplain/PlainRawFile.h"

#include "core/MainThreadDispatcher.h"
#include "core/filesystem/Utf8Path.h"
#include "core/image/rawplain/PlainRawRender.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace mviewer::core::rawplain
{
namespace
{

constexpr std::size_t kSampleCacheSlots = 4;

struct SampleEntry
{
    std::string key;
    Params params;
    std::vector<std::uint16_t> samples;
};

struct SampleCache
{
    std::vector<SampleEntry> entries; // most recent first, at most kSampleCacheSlots
};

std::mutex &sampleMutex()
{
    static std::mutex mutex;
    return mutex;
}

// Guards the fill future only. The worker inserts under sampleMutex, so the
// launcher must not hold that mutex: std::async can run the task before it
// returns.
std::mutex &fillMutex()
{
    static std::mutex mutex;
    return mutex;
}

std::future<void> &sampleFillSlot()
{
    static std::future<void> fill;
    return fill;
}

struct SampleListener
{
    std::uint64_t id = 0;
    std::function<void()> hook;
};

// Process-lifetime notify state. alive stays true; epoch is captured at launch
// so a later invalidation can drop a worker that has not inserted yet.
struct SampleNotify
{
    std::mutex mutex;
    std::function<void()> onFillDone;
    std::vector<SampleListener> listeners;
    std::uint64_t nextListener = 1;
    std::function<void()> openHook;
    std::atomic<bool> alive{true};
    std::atomic<std::uint64_t> epoch{1};
};

std::shared_ptr<SampleNotify> notifyState()
{
    static auto state = std::make_shared<SampleNotify>();
    return state;
}

void notePlainRawOpen()
{
    const std::shared_ptr<SampleNotify> state = notifyState();
    std::function<void()> hook;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        hook = state->openHook;
    }
    if (!hook)
    {
        return;
    }
    try
    {
        hook();
    }
    catch (...)
    {
        // @FIXME: the open hook must not escape the payload read.
    }
}

void invokePlainRawFillHook(const std::function<void()> &hook)
{
    if (!hook)
    {
        return;
    }
    try
    {
        hook();
    }
    catch (...)
    {
        // @FIXME: a fill-done hook must not escape the dispatcher.
    }
}

void postPlainRawFillHook(const std::shared_ptr<SampleNotify> &state, std::uint64_t epoch)
{
    std::function<void()> primary;
    std::vector<std::function<void()>> extra;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        if (!state->alive.load() || state->epoch.load() != epoch)
        {
            return;
        }
        primary = state->onFillDone;
        extra.reserve(state->listeners.size());
        for (const SampleListener &listener : state->listeners)
        {
            if (listener.hook)
            {
                extra.push_back(listener.hook);
            }
        }
    }
    if (!primary && extra.empty())
    {
        return;
    }
    mvcore::postToMainThread(
        [state, epoch, primary, extra]()
        {
            if (!state->alive.load() || state->epoch.load() != epoch)
            {
                return;
            }
            invokePlainRawFillHook(primary);
            for (const std::function<void()> &hook : extra)
            {
                invokePlainRawFillHook(hook);
            }
        });
}

char sampleChannel(const Params &p, int x, int y)
{
    if (p.cfa == Cfa::Mono)
    {
        return 'Y';
    }
    const CfaColor colour = cfaColorAt(p.cfa, x, y);
    if (colour == CfaColor::Red)
    {
        return 'R';
    }
    if (colour == CfaColor::Blue)
    {
        return 'B';
    }
    return 'G';
}

std::string sampleNumber(unsigned value, int bitDepth)
{
    std::string text = std::to_string(value);
    text += " (";
    text += std::to_string(bitDepth);
    text += "-bit)";
    return text;
}

std::string sampleLine(const Params &p, const std::vector<std::uint16_t> &samples, int x, int y,
                       DumpKind kind)
{
    if (x < 0 || y < 0 || x >= p.width || y >= p.height)
    {
        return {};
    }
    const int64_t idx =
        static_cast<int64_t>(y) * static_cast<int64_t>(p.width) + static_cast<int64_t>(x);
    if (idx < 0 || static_cast<std::uint64_t>(idx) >= static_cast<std::uint64_t>(samples.size()))
    {
        return {};
    }
    const unsigned value = samples[static_cast<std::size_t>(idx)];
    const std::string number = sampleNumber(value, p.bitDepth);
    if (kind == DumpKind::Gray)
    {
        return std::string("GRAY=") + number;
    }
    std::string text = "RAW ";
    text.push_back(sampleChannel(p, x, y));
    text.push_back('=');
    text += number;
    return text;
}

std::int64_t lastWriteCount(const std::string &path)
{
    try
    {
        const auto native = mviewer::core::pathFromUtf8(path);
        std::error_code ec;
        const auto stamp = std::filesystem::last_write_time(native, ec);
        if (ec)
        {
            return 0;
        }
        return static_cast<std::int64_t>(stamp.time_since_epoch().count());
    }
    catch (...)
    {
        return 0;
    }
}

std::string cacheIdentity(const std::string &path, const Params &p, int64_t fileSize)
{
    std::string key = plainRawParamKey(path);
    key.push_back('|');
    key += toString(p);
    key.push_back('|');
    key += std::to_string(fileSize);
    key.push_back('|');
    key += std::to_string(lastWriteCount(path));
    return key;
}

SampleCache &sampleCache()
{
    static SampleCache cache;
    return cache;
}

void promoteEntry(std::vector<SampleEntry> &entries, std::size_t index)
{
    if (index == 0 || index >= entries.size())
    {
        return;
    }
    SampleEntry hit = std::move(entries[index]);
    entries.erase(entries.begin() + static_cast<std::ptrdiff_t>(index));
    entries.insert(entries.begin(), std::move(hit));
}

// Caller holds sampleMutex(). Promotes a hit to the front.
SampleEntry *findEntryLocked(const std::string &id)
{
    auto &entries = sampleCache().entries;
    for (std::size_t i = 0; i < entries.size(); ++i)
    {
        if (entries[i].key != id)
        {
            continue;
        }
        promoteEntry(entries, i);
        return &entries.front();
    }
    return nullptr;
}

// Caller holds sampleMutex().
bool lookupSampleLocked(const std::string &id, int x, int y, DumpKind kind, std::string &text)
{
    const SampleEntry *hit = findEntryLocked(id);
    if (hit == nullptr)
    {
        return false;
    }
    text = sampleLine(hit->params, hit->samples, x, y, kind);
    return true;
}

void storeSample(std::string id, const Params &params, std::vector<std::uint16_t> samples)
{
    std::lock_guard<std::mutex> lock(sampleMutex());
    auto &entries = sampleCache().entries;
    for (std::size_t i = 0; i < entries.size(); ++i)
    {
        if (entries[i].key != id)
        {
            continue;
        }
        entries[i].params = params;
        entries[i].samples = std::move(samples);
        promoteEntry(entries, i);
        return;
    }
    SampleEntry entry;
    entry.key = std::move(id);
    entry.params = params;
    entry.samples = std::move(samples);
    entries.insert(entries.begin(), std::move(entry));
    if (entries.size() > kSampleCacheSlots)
    {
        entries.pop_back();
    }
}

// Caller holds fillMutex().
bool sampleFillRunning()
{
    std::future<void> &fill = sampleFillSlot();
    if (!fill.valid())
    {
        return false;
    }
    return fill.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
}

bool fillSampleCache(const std::string &path, std::uint64_t epoch)
{
    try
    {
        PlainRawFileInfo info = resolvePlainRawFile(path);
        if (!info.resolved.known)
        {
            return false;
        }
        // Identity uses the params from resolve. The read may raise bit depth;
        // the stored samples still answer later lookups of that same identity.
        const std::string id = cacheIdentity(path, info.resolved.params, info.fileSize);
        const std::shared_ptr<SampleNotify> state = notifyState();
        if (!state->alive.load() || state->epoch.load() != epoch)
        {
            return false;
        }
        notePlainRawOpen();
        std::vector<std::uint16_t> samples;
        if (!readPlainRawSamples(path, info, samples, nullptr))
        {
            return false;
        }
        if (!state->alive.load() || state->epoch.load() != epoch)
        {
            return false;
        }
        storeSample(id, info.resolved.params, std::move(samples));
        return true;
    }
    catch (...)
    {
        return false;
    }
}

void startSampleFill(const std::string &path)
{
    std::lock_guard<std::mutex> lock(fillMutex());
    if (sampleFillRunning())
    {
        return;
    }
    const std::shared_ptr<SampleNotify> state = notifyState();
    const std::uint64_t epoch = state->epoch.load();
    sampleFillSlot() = std::async(std::launch::async,
                                  [path, state, epoch]()
                                  {
                                      try
                                      {
                                          if (fillSampleCache(path, epoch))
                                          {
                                              postPlainRawFillHook(state, epoch);
                                          }
                                      }
                                      catch (...)
                                      {
                                          // @FIXME: a failed fill must not escape the worker.
                                      }
                                  });
}

std::string readAndStoreSample(const std::string &path, PlainRawFileInfo info,
                               const std::string &id, int x, int y, DumpKind kind)
{
    notePlainRawOpen();
    std::vector<std::uint16_t> samples;
    if (!readPlainRawSamples(path, info, samples, nullptr))
    {
        return {};
    }
    const std::string text = sampleLine(info.resolved.params, samples, x, y, kind);
    storeSample(id, info.resolved.params, std::move(samples));
    return text;
}

} // namespace

std::string plainRawSampleText(const std::string &path, int x, int y, SampleRead mode)
{
    try
    {
        if (!isPlainRawPath(path))
        {
            return {};
        }
        PlainRawFileInfo info = resolvePlainRawFile(path);
        if (!info.resolved.known)
        {
            return {};
        }
        const DumpKind kind = dumpKindForPath(path);
        const std::string id = cacheIdentity(path, info.resolved.params, info.fileSize);
        bool hit = false;
        std::string text;
        {
            std::lock_guard<std::mutex> lock(sampleMutex());
            hit = lookupSampleLocked(id, x, y, kind, text);
        }
        if (hit)
        {
            return text;
        }
        if (mode == SampleRead::CachedOrAsync)
        {
            startSampleFill(path);
            return {};
        }
        return readAndStoreSample(path, std::move(info), id, x, y, kind);
    }
    catch (...)
    {
        return {};
    }
}

CachedPlainRaw cachedPlainRawFrame(const std::string &path, SampleRead mode)
{
    try
    {
        CachedPlainRaw out;
        if (!isPlainRawPath(path))
        {
            return out;
        }
        PlainRawFileInfo info = resolvePlainRawFile(path);
        if (!info.resolved.known)
        {
            return out;
        }
        const std::string id = cacheIdentity(path, info.resolved.params, info.fileSize);
        {
            std::lock_guard<std::mutex> lock(sampleMutex());
            if (const SampleEntry *hit = findEntryLocked(id))
            {
                out.valid = true;
                out.params = hit->params;
                out.samples = hit->samples;
                return out;
            }
        }
        if (mode == SampleRead::CachedOrAsync)
        {
            startSampleFill(path);
            return out;
        }
        notePlainRawOpen();
        std::vector<std::uint16_t> samples;
        if (!readPlainRawSamples(path, info, samples, nullptr))
        {
            return out;
        }
        out.valid = true;
        out.params = info.resolved.params;
        out.samples = samples;
        storeSample(id, out.params, std::move(samples));
        return out;
    }
    catch (...)
    {
        return {};
    }
}

bool plainRawSampleFillIdle()
{
    try
    {
        std::lock_guard<std::mutex> lock(fillMutex());
        return !sampleFillRunning();
    }
    catch (...)
    {
        return true;
    }
}

bool waitForPlainRawSampleFills(int timeoutMs)
{
    try
    {
        if (timeoutMs < 0)
        {
            timeoutMs = 0;
        }
        const auto deadline =
            std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
        while (!plainRawSampleFillIdle())
        {
            if (std::chrono::steady_clock::now() >= deadline)
            {
                return plainRawSampleFillIdle();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return true;
    }
    catch (...)
    {
        return false;
    }
}

void setOnPlainRawSampleFillDone(std::function<void()> hook)
{
    try
    {
        const std::shared_ptr<SampleNotify> state = notifyState();
        std::lock_guard<std::mutex> lock(state->mutex);
        state->onFillDone = std::move(hook);
    }
    catch (...)
    {
        // @FIXME: installing the hook must not throw into the caller.
    }
}

std::uint64_t addOnPlainRawSampleFillDone(std::function<void()> hook)
{
    try
    {
        if (!hook)
        {
            return 0;
        }
        const std::shared_ptr<SampleNotify> state = notifyState();
        std::lock_guard<std::mutex> lock(state->mutex);
        const std::uint64_t id = state->nextListener++;
        if (id == 0)
        {
            return 0;
        }
        SampleListener listener;
        listener.id = id;
        listener.hook = std::move(hook);
        state->listeners.push_back(std::move(listener));
        return id;
    }
    catch (...)
    {
        return 0;
    }
}

void removeOnPlainRawSampleFillDone(std::uint64_t id)
{
    try
    {
        if (id == 0)
        {
            return;
        }
        const std::shared_ptr<SampleNotify> state = notifyState();
        std::lock_guard<std::mutex> lock(state->mutex);
        std::vector<SampleListener> &listeners = state->listeners;
        listeners.erase(std::remove_if(listeners.begin(), listeners.end(),
                                       [id](const SampleListener &listener)
                                       { return listener.id == id; }),
                        listeners.end());
    }
    catch (...)
    {
        // @FIXME: dropping a listener must not throw into the caller.
    }
}

void setPlainRawSampleOpenHook(std::function<void()> hook)
{
    try
    {
        const std::shared_ptr<SampleNotify> state = notifyState();
        std::lock_guard<std::mutex> lock(state->mutex);
        state->openHook = std::move(hook);
    }
    catch (...)
    {
        // @FIXME: installing the open hook must not throw into the caller.
    }
}

} // namespace mviewer::core::rawplain
