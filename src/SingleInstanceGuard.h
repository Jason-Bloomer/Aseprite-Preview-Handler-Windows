#pragma once
#include <mutex>

class IActivePreviewInstance {
public:
    virtual ~IActivePreviewInstance() = default;
    virtual void ForceReleaseResources() noexcept = 0;
};

class SingleInstanceRegistry {
public:
    static SingleInstanceRegistry& Get() noexcept {
        static SingleInstanceRegistry instance;
        return instance;
    }

    void ClaimActive(IActivePreviewInstance* next) noexcept {
        IActivePreviewInstance* prev = nullptr;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_active == next) return;
            prev = m_active;
            m_active = next;
        }
        if (prev) {
            prev->ForceReleaseResources();
        }
    }

    void ReleaseIfActive(IActivePreviewInstance* inst) noexcept {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_active == inst) {
            m_active = nullptr;
        }
    }

private:
    SingleInstanceRegistry() = default;
    std::mutex m_mutex;
    IActivePreviewInstance* m_active = nullptr;
};
