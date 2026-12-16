#pragma once
#ifdef _WIN32
#include "platform/aux_display.h"
#include <imgui.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <array>
#include <chrono>
#include <optional>
#include <vector>

namespace RoboGo::platform {
// Exists on the main UI thread. The main renderer owns the queue, command list and fence.
class WindowsAuxDisplay {
public:
    std::vector<AuxMonitor> Monitors(HWND main) const;
    bool Open(HWND main, const std::string &id, bool preview, bool fullscreen, WINDOWPLACEMENT &restore);
    void Close(std::string reason = {});
    bool Swap(HWND main, bool fullscreen, WINDOWPLACEMENT &restore);
    AuxDisplayStatus Status() const { return status_; }
    ImVec2 Size() const;
    std::optional<ImVec2> TakeClick();
    bool TakeCancel();
    bool HasInput(HWND main) const;
    int PointerDisplay(HWND main) const;
    void Maintain(HWND main, ID3D12Device *, ID3D12CommandQueue *, UINT64 completed, bool fullscreen, WINDOWPLACEMENT &restore);
    void Record(ID3D12GraphicsCommandList *, ImDrawData *, std::uint64_t frame_id);
    void Submitted(UINT64 fence);
    void CancelRecord();
    void Release(bool safe);
private:
    template<class T> using ComPtr = Microsoft::WRL::ComPtr<T>;
    using Clock = std::chrono::steady_clock;
    static LRESULT CALLBACK Proc(HWND, UINT, WPARAM, LPARAM);
    bool Place(HWND main, const RECT &rectangle, bool preview);
    bool CreateChain(ID3D12Device *, ID3D12CommandQueue *);
    bool LoadBuffers(ID3D12Device *);
    void Present();
    void TearDownChain(bool safe);
    AuxDisplayStatus status_;
    HWND window_ = nullptr;
    std::string desk_device_;
    RECT front_work_{}, front_full_{};
    std::uint64_t recorded_frame_id_ = 0;
    std::optional<ImVec2> click_;
    AuxTap tap_;
    bool cancel_ = false;
    bool layout_dirty_ = true, recorded_ = false, pending_present_ = false;
    Clock::time_point monitor_check_{};
    ComPtr<IDXGISwapChain3> chain_;
    ComPtr<ID3D12DescriptorHeap> rtv_;
    std::array<ComPtr<ID3D12Resource>, 2> buffers_;
    std::array<D3D12_CPU_DESCRIPTOR_HANDLE, 2> handles_{};
    HANDLE latency_ = nullptr;
    bool ready_token_ = false;
    UINT64 last_use_ = 0;
    UINT width_ = 0, height_ = 0;
};
} // namespace RoboGo::platform
#endif
