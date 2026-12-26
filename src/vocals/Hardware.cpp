#include "vocals/Hardware.h"

#include <windows.h>
#include <dxgi1_4.h>

namespace sonarium {

Hardware Hardware::detect() {
    Hardware h;
    h.processor = juce::SystemStats::getCpuModel().trim();
    // Hyper-threads do not calculate faster together, and playback needs a core too
    h.threads = std::clamp(juce::SystemStats::getNumPhysicalCpus() - 2, 1, 16);
    MEMORYSTATUSEX memory {};
    memory.dwLength = sizeof(memory);
    if (GlobalMemoryStatusEx(&memory)) {
        h.memory = (juce::int64) memory.ullTotalPhys;
        h.freeMemory = (juce::int64) memory.ullAvailPhys;
    }

    const auto library = LoadLibraryW(L"dxgi.dll"); // not linked, as only this question needs it
    if (library == nullptr)
        return h;
    using Create = HRESULT(WINAPI*)(REFIID, void**);
    IDXGIFactory1* factory = nullptr;
    if (const auto create = reinterpret_cast<Create>(reinterpret_cast<void*>(GetProcAddress(library, "CreateDXGIFactory1"))); create != nullptr && SUCCEEDED(create(__uuidof(IDXGIFactory1), (void**) &factory))) {
        juce::int64 best = -1;
        IDXGIAdapter1* adapter = nullptr;
        for (UINT i = 0; factory->EnumAdapters1(i, &adapter) == S_OK; ++i) {
            DXGI_ADAPTER_DESC1 d {};
            if (SUCCEEDED(adapter->GetDesc1(&d)) && (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0 && (juce::int64) d.DedicatedVideoMemory > best) {
                best = (juce::int64) d.DedicatedVideoMemory;
                h.graphics = juce::String(d.Description).trim();
                h.nvidia = d.VendorId == 0x10de;
                h.sharedMemory = best < (juce::int64) 1 << 30;
                h.videoMemory = h.sharedMemory ? std::min(h.freeMemory, (juce::int64) d.SharedSystemMemory) : best;
                IDXGIAdapter3* adapter3 = nullptr;
                DXGI_QUERY_VIDEO_MEMORY_INFO info {};
                if (! h.sharedMemory && SUCCEEDED(adapter->QueryInterface(__uuidof(IDXGIAdapter3), (void**) &adapter3))) {
                    if (SUCCEEDED(adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)) && info.Budget > 0)
                        h.videoMemory = (juce::int64) info.Budget; // less what Windows and other programs hold
                    adapter3->Release();
                }
            }
            adapter->Release();
        }
        factory->Release();
    }
    FreeLibrary(library);
    return h;
}

} // namespace sonarium
