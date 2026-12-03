#include "core/image/yuv/YuvSampleProbe.h"

#include "core/MainThreadDispatcher.h"
#include "core/filesystem/Utf8Path.h"
#include "core/image/yuv/YuvFile.h"
#include "core/image/yuv/YuvSource.h"
#include "core/scheduler/TaskScheduler.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace mviewer::core::yuv
{
namespace
{

constexpr std::size_t kCacheSlots = 4;

struct Entry
{
    std::string path;
    int64_t frameIndex = 0;
    std::string suffix;
    uint64_t revision = 0;
    int64_t fileSize = 0;
    Format format;
    YuvPlanes planes;
};

bool sameKey(const Entry &entry, const std::string &path, int64_t frameIndex,
             const std::string &suffix, uint64_t revision, int64_t fileSize)
{
    return entry.path == path && entry.frameIndex == frameIndex && entry.suffix == suffix &&
           entry.revision == revision && entry.fileSize == fileSize;
}

std::string cacheKey(const std::string &path, int64_t frameIndex, const std::string &suffix,
                     uint64_t revision, int64_t fileSize)
{
    std::string key = path;
    key.push_back('\n');
    key += std::to_string(frameIndex);
    key.push_back('\n');
    key += suffix;
    key.push_back('\n');
    key += std::to_string(revision);
    key.push_back('\n');
    key += std::to_string(fileSize);
    return key;
}

int64_t currentFileSize(const std::string &path)
{
    std::error_code ec;
    const auto size = std::filesystem::file_size(mviewer::core::pathFromUtf8(path), ec);
    if (ec)
    {
        return -1;
    }
    return static_cast<int64_t>(size);
}

void promote(std::vector<Entry> &entries, std::size_t index)
{
    if (index == 0 || index >= entries.size())
    {
        return;
    }
    Entry hit = std::move(entries[index]);
    entries.erase(entries.begin() + static_cast<std::ptrdiff_t>(index));
    entries.insert(entries.begin(), std::move(hit));
}

Entry *findEntry(std::vector<Entry> &entries, const std::string &path, int64_t frameIndex,
                 const std::string &suffix, uint64_t revision, int64_t fileSize)
{
    for (std::size_t i = 0; i < entries.size(); ++i)
    {
        if (!sameKey(entries[i], path, frameIndex, suffix, revision, fileSize))
        {
            continue;
        }
        promote(entries, i);
        return &entries.front();
    }
    return nullptr;
}

void insertEntry(std::vector<Entry> &entries, Entry entry)
{
    for (std::size_t i = 0; i < entries.size(); ++i)
    {
        if (!sameKey(entries[i], entry.path, entry.frameIndex, entry.suffix, entry.revision,
                     entry.fileSize))
        {
            continue;
        }
        entries[i] = std::move(entry);
        promote(entries, i);
        return;
    }
    entries.insert(entries.begin(), std::move(entry));
    if (entries.size() > kCacheSlots)
    {
        entries.pop_back();
    }
}

void eraseInflight(std::vector<std::string> &keys, const std::string &key)
{
    keys.erase(std::remove(keys.begin(), keys.end(), key), keys.end());
}

bool inflightHas(const std::vector<std::string> &keys, const std::string &key)
{
    return std::find(keys.begin(), keys.end(), key) != keys.end();
}

} // namespace

struct YuvSampleProbe::ProbeState
{
    std::mutex mutex;
    std::vector<Entry> entries;
    std::vector<std::string> inflight;
    uint64_t reads = 0;
    uint64_t epoch = 0;
    struct Listener
    {
        uint64_t id = 0;
        std::function<void()> hook;
    };

    std::function<void()> onFillDone;
    std::vector<Listener> listeners;
    uint64_t nextListener = 1;
    std::function<void()> openHook;
    std::atomic<bool> alive{true};
};

namespace
{

void noteOpen(const std::shared_ptr<YuvSampleProbe::ProbeState> &state)
{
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
        // @FIXME: the open hook must not propagate.
    }
}

bool loadFrame(const std::shared_ptr<YuvSampleProbe::ProbeState> &state, const std::string &path,
               int64_t frameIndex, Format &format, YuvPlanes &planes)
{
    noteOpen(state);
    OpenedYuvFile opened;
    if (!openYuvFile(path, opened) || !opened.info.known || frameIndex >= opened.info.frameCount)
    {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        if (!state->alive.load())
        {
            return false;
        }
        ++state->reads;
    }
    YuvPlanes unpacked;
    if (!readYuvFrame(opened.info, frameIndex, opened.read, unpacked, nullptr))
    {
        return false;
    }
    format = opened.info.format;
    planes = std::move(unpacked);
    return true;
}

void invokeFillHook(const std::function<void()> &hook)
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
        // @FIXME: the fill-done hook must not propagate out of the dispatcher.
    }
}

struct CopiedFillHooks
{
    std::function<void()> primary;
    std::vector<std::function<void()>> extra;
};

CopiedFillHooks copyFillHooks(const std::shared_ptr<YuvSampleProbe::ProbeState> &state)
{
    CopiedFillHooks copied;
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive.load())
    {
        return copied;
    }
    copied.primary = state->onFillDone;
    copied.extra.reserve(state->listeners.size());
    for (const YuvSampleProbe::ProbeState::Listener &listener : state->listeners)
    {
        if (listener.hook)
        {
            copied.extra.push_back(listener.hook);
        }
    }
    return copied;
}

void postFillHook(const std::shared_ptr<YuvSampleProbe::ProbeState> &state)
{
    CopiedFillHooks copied = copyFillHooks(state);
    if (!copied.primary && copied.extra.empty())
    {
        return;
    }
    mvcore::postToMainThread(
        [state, copied = std::move(copied)]()
        {
            if (!state->alive.load())
            {
                return;
            }
            invokeFillHook(copied.primary);
            for (const std::function<void()> &hook : copied.extra)
            {
                invokeFillHook(hook);
            }
        });
}

void runFill(const std::shared_ptr<YuvSampleProbe::ProbeState> &state, const std::string &path,
             int64_t frameIndex, const std::string &suffix, uint64_t revision, int64_t fileSize,
             uint64_t epoch)
{
    try
    {
        if (!state->alive.load())
        {
            return;
        }
        Format format;
        YuvPlanes planes;
        if (!loadFrame(state, path, frameIndex, format, planes))
        {
            return;
        }
        Entry entry;
        entry.path = path;
        entry.frameIndex = frameIndex;
        entry.suffix = suffix;
        entry.revision = revision;
        entry.fileSize = fileSize;
        entry.format = format;
        entry.planes = std::move(planes);
        bool stored = false;
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            if (state->alive.load() && state->epoch == epoch)
            {
                insertEntry(state->entries, std::move(entry));
                stored = true;
            }
        }
        if (stored)
        {
            postFillHook(state);
        }
    }
    catch (...)
    {
        // @FIXME: a failed fill skips the store and must not escape the worker.
    }
}

void clearInflight(const std::shared_ptr<YuvSampleProbe::ProbeState> &state, const std::string &key)
{
    std::lock_guard<std::mutex> lock(state->mutex);
    eraseInflight(state->inflight, key);
}

void scheduleFill(const std::shared_ptr<YuvSampleProbe::ProbeState> &state, const std::string &path,
                  int64_t frameIndex, const std::string &suffix, uint64_t revision,
                  int64_t fileSize)
{
    const std::string key = cacheKey(path, frameIndex, suffix, revision, fileSize);
    uint64_t epoch = 0;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        if (!state->alive.load())
        {
            return;
        }
        if (findEntry(state->entries, path, frameIndex, suffix, revision, fileSize) != nullptr)
        {
            return;
        }
        if (inflightHas(state->inflight, key))
        {
            return;
        }
        state->inflight.push_back(key);
        epoch = state->epoch;
    }
    const auto handle = TaskScheduler::instance().submit(
        TaskScheduler::Priority::Analysis, [=](const TaskScheduler::TaskContext &)
        { runFill(state, path, frameIndex, suffix, revision, fileSize, epoch); }, {},
        std::chrono::steady_clock::time_point::max(),
        [state, key]() { clearInflight(state, key); });
    if (!handle)
    {
        clearInflight(state, key);
    }
}

bool blockingLoad(const std::shared_ptr<YuvSampleProbe::ProbeState> &state, const std::string &path,
                  int64_t frameIndex, const std::string &suffix, uint64_t revision,
                  int64_t fileSize, Format &format, YuvPlanes &planes)
{
    uint64_t epoch = 0;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        epoch = state->epoch;
    }
    Format loaded;
    YuvPlanes unpacked;
    if (!loadFrame(state, path, frameIndex, loaded, unpacked))
    {
        return false;
    }
    format = loaded;
    planes = unpacked;
    Entry entry;
    entry.path = path;
    entry.frameIndex = frameIndex;
    entry.suffix = suffix;
    entry.revision = revision;
    entry.fileSize = fileSize;
    entry.format = loaded;
    entry.planes = std::move(unpacked);
    std::lock_guard<std::mutex> lock(state->mutex);
    if (state->alive.load() && state->epoch == epoch)
    {
        insertEntry(state->entries, std::move(entry));
    }
    return true;
}

struct KeyParts
{
    std::string suffix;
    uint64_t revision = 0;
    int64_t fileSize = -1;
};

bool keyPartsFor(const std::string &path, int64_t frameIndex, KeyParts &parts)
{
    if (frameIndex < 0)
    {
        return false;
    }
    parts.suffix = yuvCacheKeySuffix(path);
    parts.revision = YuvParamStore::instance().revision();
    parts.fileSize = currentFileSize(path);
    return parts.fileSize >= 0;
}

} // namespace

YuvSampleProbe::YuvSampleProbe() : m_state(std::make_shared<ProbeState>())
{
}

YuvSampleProbe::~YuvSampleProbe()
{
    if (m_state)
    {
        m_state->alive.store(false);
    }
}

YuvSampleProbe &YuvSampleProbe::instance()
{
    static YuvSampleProbe probe;
    return probe;
}

YuvSample YuvSampleProbe::sample(const std::string &path, int64_t frameIndex, int x, int y,
                                 SampleRead mode)
{
    YuvSample invalid;
    invalid.x = x;
    invalid.y = y;
    invalid.frameIndex = frameIndex;
    try
    {
        if (!m_state)
        {
            return invalid;
        }
        KeyParts parts;
        if (!keyPartsFor(path, frameIndex, parts))
        {
            return invalid;
        }
        {
            std::lock_guard<std::mutex> lock(m_state->mutex);
            if (Entry *hit = findEntry(m_state->entries, path, frameIndex, parts.suffix,
                                       parts.revision, parts.fileSize))
            {
                YuvSample found = sampleYuvPlanes(hit->planes, hit->format, x, y);
                found.frameIndex = frameIndex;
                return found;
            }
        }
        if (mode == SampleRead::CachedOrAsync)
        {
            scheduleFill(m_state, path, frameIndex, parts.suffix, parts.revision, parts.fileSize);
            return invalid;
        }
        Format format;
        YuvPlanes planes;
        if (!blockingLoad(m_state, path, frameIndex, parts.suffix, parts.revision, parts.fileSize,
                          format, planes))
        {
            return invalid;
        }
        YuvSample found = sampleYuvPlanes(planes, format, x, y);
        found.frameIndex = frameIndex;
        return found;
    }
    catch (...)
    {
        return invalid;
    }
}

void YuvSampleProbe::clear()
{
    if (!m_state)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(m_state->mutex);
    m_state->entries.clear();
    ++m_state->epoch;
}

uint64_t YuvSampleProbe::readCount() const
{
    if (!m_state)
    {
        return 0;
    }
    std::lock_guard<std::mutex> lock(m_state->mutex);
    return m_state->reads;
}

void YuvSampleProbe::setOnFillDone(std::function<void()> hook)
{
    if (!m_state)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(m_state->mutex);
    m_state->onFillDone = std::move(hook);
}

uint64_t YuvSampleProbe::addOnFillDone(std::function<void()> hook)
{
    if (!m_state || !hook)
    {
        return 0;
    }
    std::lock_guard<std::mutex> lock(m_state->mutex);
    const uint64_t id = m_state->nextListener++;
    if (id == 0)
    {
        return 0;
    }
    ProbeState::Listener listener;
    listener.id = id;
    listener.hook = std::move(hook);
    m_state->listeners.push_back(std::move(listener));
    return id;
}

void YuvSampleProbe::removeOnFillDone(uint64_t id)
{
    if (!m_state || id == 0)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(m_state->mutex);
    std::vector<ProbeState::Listener> &listeners = m_state->listeners;
    listeners.erase(std::remove_if(listeners.begin(), listeners.end(),
                                   [id](const ProbeState::Listener &listener)
                                   { return listener.id == id; }),
                    listeners.end());
}

void YuvSampleProbe::setOpenHook(std::function<void()> hook)
{
    if (!m_state)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(m_state->mutex);
    m_state->openHook = std::move(hook);
}

bool YuvSampleProbe::waitForFills(int timeoutMs)
{
    try
    {
        if (timeoutMs < 0)
        {
            timeoutMs = 0;
        }
        return TaskScheduler::instance().drain(TaskScheduler::AnalysisPool,
                                               std::chrono::milliseconds(timeoutMs));
    }
    catch (...)
    {
        return false;
    }
}

bool YuvSampleProbe::copyPlanes(const std::string &path, int64_t frameIndex, SampleRead mode,
                                Format &format, YuvPlanes &planes)
{
    try
    {
        if (!m_state)
        {
            return false;
        }
        KeyParts parts;
        if (!keyPartsFor(path, frameIndex, parts))
        {
            return false;
        }
        {
            std::lock_guard<std::mutex> lock(m_state->mutex);
            if (Entry *hit = findEntry(m_state->entries, path, frameIndex, parts.suffix,
                                       parts.revision, parts.fileSize))
            {
                format = hit->format;
                planes = hit->planes;
                return true;
            }
        }
        if (mode == SampleRead::CachedOrAsync)
        {
            scheduleFill(m_state, path, frameIndex, parts.suffix, parts.revision, parts.fileSize);
            return false;
        }
        return blockingLoad(m_state, path, frameIndex, parts.suffix, parts.revision, parts.fileSize,
                            format, planes);
    }
    catch (...)
    {
        return false;
    }
}

CachedYuvFrame cachedYuvFrame(const std::string &path, int64_t frameIndex, SampleRead mode)
{
    CachedYuvFrame out;
    try
    {
        if (!YuvSampleProbe::instance().copyPlanes(path, frameIndex, mode, out.format, out.planes))
            return {};
        out.valid = true;
        return out;
    }
    catch (...)
    {
        return {};
    }
}

YuvSamplePatch readCachedYuvRect(const std::string &path, int64_t frameIndex, int x0, int y0, int w,
                                 int h, SampleRead mode)
{
    try
    {
        Format format;
        YuvPlanes planes;
        if (!YuvSampleProbe::instance().copyPlanes(path, frameIndex, mode, format, planes))
        {
            return {};
        }
        return readCachedYuvRect(planes, format, x0, y0, w, h);
    }
    catch (...)
    {
        return {};
    }
}

YuvRoiStats computeYuvRoiStats(const std::string &path, int64_t frameIndex, int x0, int y0, int w,
                               int h, SampleRead mode)
{
    try
    {
        Format format;
        YuvPlanes planes;
        if (!YuvSampleProbe::instance().copyPlanes(path, frameIndex, mode, format, planes))
        {
            return {};
        }
        return computeYuvRoiStats(planes, format, x0, y0, w, h);
    }
    catch (...)
    {
        return {};
    }
}

} // namespace mviewer::core::yuv
