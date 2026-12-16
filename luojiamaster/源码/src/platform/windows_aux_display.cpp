#ifdef _WIN32
#include "platform/windows_aux_display.h"
#include "imgui_impl_dx12.h"
#include "platform/imgui_dx12_backend.h"
#include "platform/platform_util.h"
#include "luojiamaster_brand.h"
#include <algorithm>
#include <utility>
#include <windowsx.h>

namespace RoboGo::platform {
namespace {
constexpr wchar_t kAuxClass[] = L"luojiamaster.AuxDisplay";
struct Screen {
    AuxMonitor description;
    RECT full;
    RECT work;
    bool primary;
};
struct Screens {
    HMONITOR main;
    std::vector<Screen> values;
};

BOOL CALLBACK CollectScreen(HMONITOR monitor, HDC, LPRECT, LPARAM context) {
    auto &list = *reinterpret_cast<Screens *>(context);
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, reinterpret_cast<MONITORINFO *>(&info))) return TRUE;
    DISPLAY_DEVICEW physical{};
    physical.cb = sizeof(physical);
    const bool known = EnumDisplayDevicesW(info.szDevice, 0, &physical, EDD_GET_DEVICE_INTERFACE_NAME);
    // Pick the monitor interface path when possible. DISPLAY1/2 can be reassigned after unplugging.
    const auto id = platform_util::PathToUtf8(known && physical.DeviceID[0] ? physical.DeviceID : info.szDevice);
    std::wstring name(info.szDevice);
    const auto digit = name.find_last_not_of(L"0123456789");
    const auto number = name.substr(digit == std::wstring::npos ? 0 : digit + 1);
    const auto &rect = info.rcMonitor;
    const auto label = "显示器 " + platform_util::PathToUtf8(number) + "  " +
        std::to_string(rect.right - rect.left) + "×" + std::to_string(rect.bottom - rect.top);
    list.values.push_back({{id, label, monitor == list.main}, rect, info.rcWork, (info.dwFlags & MONITORINFOF_PRIMARY) != 0});
    return TRUE;
}

std::vector<Screen> ScreensFor(HWND main) {
    Screens screens{MonitorFromWindow(main, MONITOR_DEFAULTTONEAREST), {}};
    EnumDisplayMonitors(nullptr, nullptr, CollectScreen, reinterpret_cast<LPARAM>(&screens));
    return screens.values;
}

const Screen *Find(const std::vector<Screen> &screens, const std::string &id) {
    for (const auto &s : screens) if (s.description.id == id) return &s;
    return nullptr;
}

RECT FitToWork(RECT window, const RECT &from, const RECT &to) {
    const LONG w = std::min(window.right - window.left, to.right - to.left);
    const LONG h = std::min(window.bottom - window.top, to.bottom - to.top);
    const LONG x = std::clamp(to.left + window.left - from.left, to.left, to.right - w);
    const LONG y = std::clamp(to.top + window.top - from.top, to.top, to.bottom - h);
    return {x, y, x + w, y + h};
}

bool MoveTo(HWND window, const RECT &rect, UINT flags) {
    return SetWindowPos(window, nullptr, rect.left, rect.top,
                        rect.right - rect.left, rect.bottom - rect.top,
                        flags | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}
bool MoveMatch(HWND main, const Screen &from, const Screen &to, bool fullscreen, WINDOWPLACEMENT &restore) {
    const bool maximized = !fullscreen && IsZoomed(main);
    WINDOWPLACEMENT placement{sizeof(placement)};
    RECT current{};
    if (!GetWindowPlacement(main, &placement) || !GetWindowRect(main, &current)) return false;
    // WINDOWPLACEMENT's normal rectangle is in workspace coordinates (which exclude a top/left taskbar).
    const auto shift_normal = [&](RECT box) {
        OffsetRect(&box, from.work.left - from.full.left, from.work.top - from.full.top);
        box = FitToWork(box, from.work, to.work);
        OffsetRect(&box, to.full.left - to.work.left, to.full.top - to.work.top);
        return box;
    };
    if (maximized) {
        placement.rcNormalPosition = shift_normal(placement.rcNormalPosition);
        placement.showCmd = SW_RESTORE;
        if (!SetWindowPlacement(main, &placement)) return false;
        ShowWindow(main, SW_MAXIMIZE);
    } else {
        if (!MoveTo(main, fullscreen ? to.full : FitToWork(current, from.work, to.work), 0)) return false;
        if (fullscreen) restore.rcNormalPosition = shift_normal(restore.rcNormalPosition);
    }
    return true;
}
} // namespace

std::vector<AuxMonitor> WindowsAuxDisplay::Monitors(HWND main) const {
    std::vector<AuxMonitor> result;
    for (auto &screen : ScreensFor(main)) result.push_back(std::move(screen.description));
    return result;
}

bool WindowsAuxDisplay::Place(HWND main, const RECT &rectangle, bool preview) {
    const DWORD style = preview ? WS_OVERLAPPEDWINDOW : WS_POPUP;
    RECT area = rectangle;
    if (preview) {
        const LONG w = std::max(1L, area.right - area.left);
        const LONG h = std::max(1L, area.bottom - area.top);
        const LONG margin = std::min(20L, w / 16);
        const LONG width = std::clamp(w * 2 / 5, std::min(300L, w), std::min(900L, w));
        const LONG height = std::min(h, width * 9 / 16 + GetSystemMetrics(SM_CYCAPTION));
        area.left = std::max(rectangle.left, area.right - margin - width);
        area.top = std::min(rectangle.top + margin, area.bottom - height);
        area.right = area.left + width;
        area.bottom = area.top + height;
    }
    if (!window_) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hIcon = reinterpret_cast<HICON>(SendMessageW(main, WM_GETICON, ICON_SMALL, 0));
        wc.lpszClassName = kAuxClass;
        if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
        window_ = CreateWindowExW(WS_EX_TOOLWINDOW, kAuxClass,
                                    LUOJIAMASTER_PRODUCT_W L" · 桌边信息屏", style, area.left, area.top,
                                    area.right-area.left, area.bottom-area.top, main, nullptr, wc.hInstance, this);
        if (!window_) return false;
    } else {
        SetWindowLongPtrW(window_, GWL_STYLE, style);
        if (!MoveTo(window_, area, SWP_FRAMECHANGED)) return false;
    }
    ShowWindow(window_, SW_SHOWNOACTIVATE);
    return true;
}

bool WindowsAuxDisplay::Open(HWND main, const std::string &id, bool preview,
                             bool fullscreen, WINDOWPLACEMENT &restore) {
    const auto screens = ScreensFor(main);
    const auto current = std::find_if(screens.begin(), screens.end(), [](const Screen &s) {
        return s.description.main_window;
    });
    if (current == screens.end()) return false;
    const auto *front = preview ? &*current : Find(screens, id);
    const Screen *desk = &*current;
    if (!preview) {
        if (!front || screens.size() < 2) {
            status_.message = "未找到两块屏，请检查 Windows 扩展显示设置";
            return false;
        }
        if (status_.open && !status_.preview && status_.device == id && front->description.main_window) return true;
        const auto *previous_desk = Find(screens, desk_device_);
        if (previous_desk && previous_desk != front) desk = previous_desk;
        else if (desk == front) {
            desk = nullptr;
            for (const auto &candidate : screens) {
                if (&candidate != front && (!desk || candidate.primary)) desk = &candidate;
            }
            if (!desk) return false;
        }
    }
    if (!Place(main, preview ? desk->work : desk->full, preview)) {
        Close("桌边信息屏未能打开，已回到单屏");
        return false;
    }
    if (!front->description.main_window && !MoveMatch(main, *current, *front, fullscreen, restore)) {
        Close("正面比赛屏未能移动，已回到单屏");
        return false;
    }
    status_.open = true;
    status_.preview = preview;
    status_.device = front->description.id;
    desk_device_ = desk->description.id;
    front_full_ = front->full;
    front_work_ = front->work;
    status_.message.clear();
    click_.reset();
    tap_ = {};
    cancel_ = false;
    layout_dirty_ = true;
    return true;
}

void WindowsAuxDisplay::Close(std::string reason) {
    status_.open = false;
    status_.preview = false;
    status_.device.clear();
    desk_device_.clear();
    status_.message = std::move(reason);
    click_.reset();
    tap_ = {};
    cancel_ = false;
    if (window_) {
        if (GetCapture() == window_) ReleaseCapture();
        ShowWindow(window_, SW_HIDE);
    }
}

bool WindowsAuxDisplay::Swap(HWND main, bool fullscreen, WINDOWPLACEMENT &restore) {
    if (!status_.open || status_.preview) return false;
    const std::string next_front = desk_device_;
    return Open(main, next_front, false, fullscreen, restore);
}

ImVec2 WindowsAuxDisplay::Size() const {
    RECT r{};
    if (!status_.open || !window_ || IsIconic(window_) || !GetClientRect(window_, &r)) return {};
    return {static_cast<float>(r.right), static_cast<float>(r.bottom)};
}

std::optional<ImVec2> WindowsAuxDisplay::TakeClick() { return std::exchange(click_, std::nullopt); }
bool WindowsAuxDisplay::TakeCancel() { return std::exchange(cancel_,false); }

int WindowsAuxDisplay::PointerDisplay(HWND main) const {
    if (!status_.open || !window_) return 0;
    const HWND active = GetForegroundWindow();
    if (active != main && active != window_) return 0;
    POINT p{};
    if (!GetCursorPos(&p)) return 0;
    const HWND target = WindowFromPoint(p);
    return target == main ? 1 : target == window_ ? 2 : 0;
}

bool WindowsAuxDisplay::HasInput(HWND main) const {
    if (!status_.open || !window_) return false;
    const HWND active = GetForegroundWindow();
    if (active == window_ || GetFocus() == window_ || GetCapture() == window_) return true;
    POINT p{};
    return active == main && GetCursorPos(&p) && WindowFromPoint(p) == window_;
}

LRESULT CALLBACK WindowsAuxDisplay::Proc(HWND window, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (msg == WM_NCCREATE) {
        const auto *create = reinterpret_cast<CREATESTRUCTW *>(lparam);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    auto *self = reinterpret_cast<WindowsAuxDisplay *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (self) switch (msg) {
        case WM_MOUSEACTIVATE: return self->status_.preview ? MA_NOACTIVATE : MA_ACTIVATE;
        case WM_CLOSE: self->Close("桌边信息屏已收回"); return 0;
        case WM_DISPLAYCHANGE: self->layout_dirty_ = true; return 0;
        case WM_LBUTTONDOWN: self->tap_.Begin(GET_X_LPARAM(lparam),GET_Y_LPARAM(lparam)); SetCapture(window); return 0;
        case WM_MOUSEMOVE: self->tap_.Move(GET_X_LPARAM(lparam),GET_Y_LPARAM(lparam)); break;
        case WM_LBUTTONUP: {
            RECT area{}; GetClientRect(window, &area);
            POINT p{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            if (self->tap_.End(p.x,p.y) && PtInRect(&area, p))
                self->click_ = ImVec2(static_cast<float>(p.x), static_cast<float>(p.y));
            if (GetCapture() == window) ReleaseCapture();
            return 0;
        }
        case WM_CAPTURECHANGED: self->tap_ = {}; return 0;
        case WM_ERASEBKGND: return 1;
        case WM_KEYDOWN:
            if (wparam==VK_ESCAPE && !(lparam & (1u<<30))) self->cancel_=true;
            return 0;
        case WM_KEYUP: case WM_CHAR: return 0;
        case WM_NCDESTROY: self->window_ = nullptr; SetWindowLongPtrW(window, GWLP_USERDATA, 0); break;
    }
    return DefWindowProcW(window, msg, wparam, lparam);
}

bool WindowsAuxDisplay::LoadBuffers(ID3D12Device *device) {
    auto handle = rtv_->GetCPUDescriptorHandleForHeapStart();
    const auto step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    for (UINT i = 0; i < buffers_.size(); ++i) {
        if (FAILED(chain_->GetBuffer(i, IID_PPV_ARGS(&buffers_[i])))) return false;
        handles_[i] = handle;
        device->CreateRenderTargetView(buffers_[i].Get(), nullptr, handle);
        handle.ptr += step;
    }
    return true;
}

bool WindowsAuxDisplay::CreateChain(ID3D12Device *device, ID3D12CommandQueue *queue) {
    ComPtr<IDXGIFactory2> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return false;
    D3D12_DESCRIPTOR_HEAP_DESC heap{};
    heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    heap.NumDescriptors = static_cast<UINT>(buffers_.size());
    if (FAILED(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&rtv_)))) return false;
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = width_; desc.Height = height_;
    desc.BufferCount = heap.NumDescriptors;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.SampleDesc.Count = 1;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    ComPtr<IDXGISwapChain1> first;
    if (FAILED(factory->CreateSwapChainForHwnd(queue, window_, &desc, nullptr, nullptr, &first)) ||
        FAILED(first.As(&chain_)) || FAILED(chain_->SetMaximumFrameLatency(1))) return false;
    factory->MakeWindowAssociation(window_, DXGI_MWA_NO_ALT_ENTER);
    latency_ = chain_->GetFrameLatencyWaitableObject();
    return latency_ && LoadBuffers(device);
}

void WindowsAuxDisplay::Maintain(HWND main, ID3D12Device *device, ID3D12CommandQueue *queue,
                                 UINT64 complete, bool fullscreen, WINDOWPLACEMENT &restore) {
    if (status_.open && (layout_dirty_ || Clock::now() >= monitor_check_)) {
        layout_dirty_ = false;
        monitor_check_ = Clock::now() + std::chrono::seconds(1);
        const auto screens = ScreensFor(main);
        const auto *front = Find(screens, status_.device);
        const auto *desk = Find(screens, desk_device_);
        if (!front) {
            const auto remaining = std::find_if(screens.begin(), screens.end(), [](const Screen &s) {
                return s.primary;
            });
            if (const auto *target = desk ? desk : (remaining != screens.end() ? &*remaining : nullptr)) {
                // Windows may already have moved the HWND; F11's stored normal placement still belongs to the lost panel.
                const Screen lost{{}, front_full_, front_work_, false};
                if (fullscreen || !target->description.main_window)
                    MoveMatch(main, lost, *target, fullscreen, restore);
            }
            Close("正面显示器已断开，已恢复单屏比赛界面");
        } else if (!desk || (!status_.preview && desk->description.main_window && !IsIconic(main))) {
            Close("显示器布局已变，已恢复单屏比赛界面");
        } else if (!status_.preview) {
            RECT r{};
            if (GetWindowRect(window_, &r) && !EqualRect(&r, &desk->full)) MoveTo(window_, desk->full, 0);
            front_full_ = front->full;
            front_work_ = front->work;
        }
    }
    if (!status_.open) {
        if (window_ && complete >= last_use_) {
            TearDownChain(true);
            DestroyWindow(window_);
        }
        return;
    }
    if (!device || !queue) return;
    const ImVec2 size = Size();
    if (size.x <= 0 || size.y <= 0) return;
    const auto w = static_cast<UINT>(size.x), h = static_cast<UINT>(size.y);
    if (chain_ && (w != width_ || h != height_)) {
        if (complete < last_use_) return;
        for (auto &b : buffers_) b.Reset();
        if (FAILED(chain_->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT)) ||
            !LoadBuffers(device)) { Close("副屏尺寸更新失败，已回到单屏"); return; }
        pending_present_ = false;
    }
    width_ = w; height_ = h;
    if (!chain_ && !CreateChain(device, queue)) { Close("副屏画面初始化失败，已回到单屏"); return; }
    if (pending_present_) Present();
}

void WindowsAuxDisplay::Record(ID3D12GraphicsCommandList *cmd, ImDrawData *data, std::uint64_t frame_id) {
    if (!status_.open || !chain_ || !data || pending_present_ ||
        data->DisplaySize.x != width_ || data->DisplaySize.y != height_) return;
    if (!ready_token_) ready_token_ = WaitForSingleObject(latency_, 0) == WAIT_OBJECT_0;
    if (!ready_token_) return;
    const auto index = chain_->GetCurrentBackBufferIndex();
    if (index >= buffers_.size() || !buffers_[index]) return;
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = buffers_[index].Get();
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    cmd->ResourceBarrier(1, &b);
    constexpr float black[4] = {0, 0, 0, 1};
    cmd->ClearRenderTargetView(handles_[index], black, 0, nullptr);
    cmd->OMSetRenderTargets(1, &handles_[index], FALSE, nullptr);
    ImGui_ImplDX12_RenderDrawData(data, cmd);
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    cmd->ResourceBarrier(1, &b);
    recorded_frame_id_ = frame_id;
    recorded_ = true;
}

void WindowsAuxDisplay::Present() {
    // A busy or slower secondary display must not block the operator's main window.
    const HRESULT hr = chain_->Present(0, DXGI_PRESENT_DO_NOT_WAIT);
    if (hr == DXGI_ERROR_WAS_STILL_DRAWING) return;
    pending_present_ = false;
    ready_token_ = false;
    if (hr == S_OK) {
        ++status_.present_count;
        status_.last_frame_id = recorded_frame_id_;
    } else if (FAILED(hr)) Close("副屏显示中断，已回到单屏");
}

void WindowsAuxDisplay::Submitted(UINT64 fence) {
    if (!std::exchange(recorded_, false)) return;
    last_use_ = fence;
    pending_present_ = true;
    Present();
}

void WindowsAuxDisplay::CancelRecord() { recorded_ = false; }

void WindowsAuxDisplay::TearDownChain(bool safe) {
    for (auto &buffer : buffers_) { if (safe) buffer.Reset(); else buffer.Detach(); }
    if (safe) { rtv_.Reset(); chain_.Reset(); }
    else { rtv_.Detach(); chain_.Detach(); }
    if (latency_) CloseHandle(latency_);
    latency_ = nullptr;
    last_use_ = 0;
    pending_present_ = ready_token_ = recorded_ = false;
    width_ = height_ = 0;
}

void WindowsAuxDisplay::Release(bool safe) {
    if (window_ || status_.open) Close("副屏已收回，可重新打开");
    TearDownChain(safe);
    if (window_) DestroyWindow(window_);
}
} // namespace RoboGo::platform
#endif
