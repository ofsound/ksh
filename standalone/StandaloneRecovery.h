#pragma once
#include "../source/PluginProcessor.h"
#if JUCE_MAC || JUCE_IOS
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace ksh
{
// Keep the lock on a separate inode. Atomic checkpoint replacement must not
// release it, and a crashed process must never strand the lock.
class StandaloneRecovery final : private juce::Timer
{
public:
    StandaloneRecovery (PluginProcessor& owner, const juce::File& folder) : processor (owner)
    {
        if (folder.createDirectory().failed()) return;
        for (int i = 1; i <= 32; ++i)
        {
            auto candidate = folder.getChildFile ("Session-" + juce::String (i) + ".kshproject");
           #if JUCE_MAC || JUCE_IOS
            descriptor = ::open (candidate.withFileExtension (".lock").getFullPathName().toRawUTF8(),
                                 O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
            if (descriptor < 0) return;
            if (::flock (descriptor, LOCK_EX | LOCK_NB) != 0)
            {
                ::close (descriptor);
                descriptor = -1;
                continue;
            }
           #endif
            checkpoint = candidate;
            break;
        }
    }

    ~StandaloneRecovery() override
    {
        stopTimer();
        drain();
       #if JUCE_MAC || JUCE_IOS
        if (descriptor >= 0) ::close (descriptor);
       #endif
    }

    enum class Startup { normal, recovered, unavailable, unreadable };

    Startup start()
    {
        if (checkpoint == juce::File()) return Startup::unavailable;
        startTimer (1000);
        if (!checkpoint.existsAsFile()) return Startup::normal;
        juce::MemoryBlock data;
        if (processor.hasRejectedHostState() || checkpoint.getSize() > maxBytes
            || !checkpoint.loadFileAsData (data)
            || !processor.loadStateFromData (data.getData(), static_cast<int> (data.getSize()), true))
        {
            // Preserve an incompatible checkpoint even if a later save succeeds.
            auto backup = checkpoint.getSiblingFile ("Unreadable-" + juce::Uuid().toString() + ".kshproject");
            if (!checkpoint.moveFileTo (backup))
            {
                stopTimer();
                checkpoint = juce::File();
            }
            return Startup::unreadable;
        }
        processor.setProjectFile ({});
        lastEpoch = processor.getUiBridge().getDocumentEpoch();
        lastEdit = processor.editGeneration();
        return Startup::recovered;
    }

    void persisted()
    {
        drain();
        if (checkpoint != juce::File() && checkpoint.deleteFile())
            lastEdit = processor.editGeneration();
    }

    void drain() { worker.waitForJobToFinish (worker.getJob (0), -1); }

    std::function<void()> onWriteFailure;

    void poll()
    {
        if (checkpoint == juce::File() || worker.getNumJobs() != 0 || processor.hasRejectedHostState()) return;
        const auto epoch = processor.getUiBridge().getDocumentEpoch();
        if (epoch != lastEpoch)
        {
            if (lastEdit != 0 && !checkpoint.deleteFile()) return;
            lastAttempt = -10000.0;
            lastEpoch = epoch;
            lastEdit = 0;
        }
        if (!processor.isDocumentModified())
        {
            if (lastEdit != 0 && checkpoint.deleteFile()) lastEdit = 0;
            lastAttempt = -10000.0;
            return;
        }
        const auto edit = processor.editGeneration();
        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (lastEdit == edit || now - lastAttempt < 10000.0) return;
        lastAttempt = now;
        worker.addJob ([this, edit, epoch]
        {
            juce::MemoryBlock state;
            processor.getRecoveryState (state);
            if (state.isEmpty()) return;
            juce::TemporaryFile temporary (checkpoint);
            const bool staged = state.getSize() <= maxBytes
                && temporary.getFile().replaceWithData (state.getData(), state.getSize());
            if (processor.getUiBridge().getDocumentEpoch() != epoch
                || processor.hasRejectedHostState() || !processor.isDocumentModified()) return;
            if (staged && temporary.overwriteTargetFileWithTemporary())
            {
                lastEdit = edit;
                failed = false;
            }
            else
                failed = true;
        });
    }

private:
    void timerCallback() override
    {
        poll();
        const bool problem = failed.load() && processor.isDocumentModified();
        if (problem && !reported && onWriteFailure) onWriteFailure();
        reported = problem;
    }
    static constexpr int maxBytes = 16 * 1024 * 1024;
    PluginProcessor& processor;
    juce::File checkpoint;
    uint64_t lastEpoch = 0;
    double lastAttempt = -10000.0;
    bool reported = false;
    std::atomic<bool> failed { false };
    std::atomic<uint64_t> lastEdit { 0 };
    juce::ThreadPool worker { 1 };
   #if JUCE_MAC || JUCE_IOS
    int descriptor = -1;
   #endif
};
}
