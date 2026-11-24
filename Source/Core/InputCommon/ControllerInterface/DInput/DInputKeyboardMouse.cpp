// Copyright 2010 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "InputCommon/ControllerInterface/DInput/DInputKeyboardMouse.h"

#include <algorithm>

#include "Common/HRWrap.h"
#include "Common/Logging/Log.h"

#include "Core/Core.h"
#include "Core/Host.h"

#include "InputCommon/ControllerInterface/ControllerInterface.h"
#include "InputCommon/ControllerInterface/DInput/DInput.h"

// (lower would be more sensitive) user can lower sensitivity by setting range
// seems decent here ( at 8 ), I don't think anyone would need more sensitive than this
// and user can lower it much farther than they would want to with the range
#define MOUSE_AXIS_SENSITIVITY 8

// if input hasn't been received for this many ms, mouse input will be skipped
// otherwise it is just some crazy value
#define DROP_INPUT_TIME 250

namespace ciface::DInput
{
class RelativeMouseAxis final : public Core::Device::RelativeInput
{
public:
  std::string GetName() const override
  {
    return fmt::format("RelativeMouse {}{}", char('X' + m_index), (m_scale > 0) ? '+' : '-');
  }

  RelativeMouseAxis(u8 index, bool positive, const RelativeMouseState* state)
      : m_state(*state), m_index(index), m_scale(positive * 2 - 1)
  {
  }

  ControlState GetState() const override
  {
    return ControlState(m_state.GetValue().data[m_index] * m_scale);
  }

private:
  const RelativeMouseState& m_state;
  const u8 m_index;
  const s8 m_scale;
};

static const struct
{
  const BYTE code;
  const char* const name;
} named_keys[] = {
#include "InputCommon/ControllerInterface/DInput/NamedKeys.h"  // NOLINT
};

// Prevent duplicate keyboard/mouse devices. Modified by more threads.
static bool s_keyboard_mouse_exists;
static HWND s_hwnd;
static KeyboardMouse* s_keyboard_mouse;

void InitKeyboardMouse(IDirectInput8* const idi8, HWND hwnd)
{
  if (s_keyboard_mouse_exists)
    return;

  s_hwnd = hwnd;

  // Mouse and keyboard are a combined device, to allow shift+click and stuff
  // if that's dumb, I will make a VirtualDevice class that just uses ranges of inputs/outputs from
  // other devices
  // so there can be a separated Keyboard and mouse, as well as combined KeyboardMouse

  LPDIRECTINPUTDEVICE8 kb_device = nullptr;
  LPDIRECTINPUTDEVICE8 mo_device = nullptr;

  auto check = [hwnd](HRESULT result, std::string_view operation) {
    if (FAILED(result))
      ERROR_LOG_FMT(CONTROLLERINTERFACE, "KeyboardMouse {} failed (hwnd={}): {}", operation,
                    static_cast<void*>(hwnd), Common::HRWrap(result));
    return SUCCEEDED(result);
  };

  auto set_cooperative_level = [hwnd, &check](LPDIRECTINPUTDEVICE8 device,
                                               std::string_view device_name,
                                               bool* uses_foreground) {
    *uses_foreground = false;
    HRESULT result =
        device->SetCooperativeLevel(nullptr, DISCL_BACKGROUND | DISCL_NONEXCLUSIVE);
    if (SUCCEEDED(result))
      return true;

    // Some Windows configurations return E_NOTIMPL for background keyboard input. Dolphin's
    // normal hotkeys already require render-window focus by default, so use the documented
    // foreground mode with the owning top-level window on those systems.
    if (result == E_NOTIMPL && hwnd)
    {
      HWND root_window = GetAncestor(hwnd, GA_ROOT);
      if (!root_window)
        root_window = hwnd;
      result =
          device->SetCooperativeLevel(root_window, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE);
      if (SUCCEEDED(result))
      {
        *uses_foreground = true;
        NOTICE_LOG_FMT(CONTROLLERINTERFACE,
                       "KeyboardMouse {} is using foreground DirectInput mode", device_name);
        return true;
      }
    }

    return check(result, fmt::format("SetCooperativeLevel({})", device_name));
  };

  // These are "virtual" system devices, so they are always there even if we have no physical
  // mouse and keyboard plugged into the computer.
  bool keyboard_uses_foreground = false;
  const bool keyboard_ready =
      check(idi8->CreateDevice(GUID_SysKeyboard, &kb_device, nullptr),
            "CreateDevice(keyboard)") &&
      check(kb_device->SetDataFormat(&c_dfDIKeyboard), "SetDataFormat(keyboard)") &&
      set_cooperative_level(kb_device, "keyboard", &keyboard_uses_foreground);
  if (!keyboard_ready)
  {
    if (kb_device)
      kb_device->Release();
    return;
  }

  bool mouse_uses_foreground = false;
  const bool mouse_ready =
      check(idi8->CreateDevice(GUID_SysMouse, &mo_device, nullptr), "CreateDevice(mouse)") &&
      check(mo_device->SetDataFormat(&c_dfDIMouse2), "SetDataFormat(mouse)") &&
      set_cooperative_level(mo_device, "mouse", &mouse_uses_foreground);
  if (!mouse_ready && mo_device)
  {
    mo_device->Release();
    mo_device = nullptr;
    WARN_LOG_FMT(CONTROLLERINTERFACE,
                 "DirectInput mouse is unavailable; keeping keyboard input active");
  }

  g_controller_interface.AddDevice(std::make_shared<KeyboardMouse>(
      kb_device, mo_device, keyboard_uses_foreground, mouse_uses_foreground, hwnd));
}

void SetKeyboardMouseWindow(HWND hwnd)
{
  s_hwnd = hwnd;
  if (s_keyboard_mouse)
    s_keyboard_mouse->ChangeWindow(hwnd);
}

KeyboardMouse::~KeyboardMouse()
{
  s_keyboard_mouse = nullptr;
  s_keyboard_mouse_exists = false;

  // Independently of the order in which we do these, if we put a breakpoint on Unacquire() (or in
  // any place in the call stack before this), when refreshing devices from the UI, on the second
  // attempt, it will get stuck in an infinite (while) loop inside dinput8.dll. Given that it can't
  // be otherwise be reproduced (not even with sleeps), we can just ignore the problem.

  // kb
  m_kb_device->Unacquire();
  m_kb_device->Release();
  if (m_mo_device)
  {
    m_mo_device->Unacquire();
    m_mo_device->Release();
  }
}

KeyboardMouse::KeyboardMouse(const LPDIRECTINPUTDEVICE8 kb_device,
                             const LPDIRECTINPUTDEVICE8 mo_device,
                             bool keyboard_uses_foreground, bool mouse_uses_foreground, HWND window)
    : m_kb_device(kb_device), m_mo_device(mo_device),
      m_keyboard_uses_foreground(keyboard_uses_foreground),
      m_mouse_uses_foreground(mouse_uses_foreground), m_window(window),
      m_last_update(GetTickCount()), m_state_in()
{
  s_keyboard_mouse = this;
  s_keyboard_mouse_exists = true;

  if (FAILED(m_kb_device->Acquire()))
    WARN_LOG_FMT(CONTROLLERINTERFACE, "Keyboard device failed to acquire. We'll retry later");
  if (m_mo_device && FAILED(m_mo_device->Acquire()))
    WARN_LOG_FMT(CONTROLLERINTERFACE, "Mouse device failed to acquire. We'll retry later");

  // KEYBOARD
  // add keys
  for (u8 i = 0; i < sizeof(named_keys) / sizeof(*named_keys); ++i)
    AddInput(new Key(i, m_state_in.keyboard[named_keys[i].code]));

  // Add combined left/right modifiers with consistent naming across platforms.
  AddCombinedInput("Alt", {"LMENU", "RMENU"});
  AddCombinedInput("Shift", {"LSHIFT", "RSHIFT"});
  AddCombinedInput("Ctrl", {"LCONTROL", "RCONTROL"});

  if (m_mo_device)
  {
    DIDEVCAPS mouse_caps = {};
    mouse_caps.dwSize = sizeof(mouse_caps);
    m_mo_device->GetCapabilities(&mouse_caps);
    // mouse buttons
    // We don't use caps here due to reporting inconsistencies
    for (u8 i = 0; i < std::size(m_state_in.mouse.rgbButtons); ++i)
      AddInput(new Button(i, m_state_in.mouse.rgbButtons[i]));
    // mouse axes
    for (unsigned int i = 0; i < mouse_caps.dwAxes; ++i)
    {
      const LONG& ax = (&m_state_in.mouse.lX)[i];

      // each axis gets a negative and a positive input instance associated with it
      AddInput(new Axis(i, ax, (2 == i) ? -1 : -MOUSE_AXIS_SENSITIVITY));
      AddInput(new Axis(i, ax, -(2 == i) ? 1 : MOUSE_AXIS_SENSITIVITY));
    }

    // cursor, with a hax for-loop
    for (unsigned int i = 0; i < 4; ++i)
      AddInput(new Cursor(!!(i & 2), (&m_state_in.cursor.x)[i / 2], !!(i & 1)));

    // Raw relative mouse movement.
    for (unsigned int i = 0; i != mouse_caps.dwAxes; ++i)
    {
      AddInput(new RelativeMouseAxis(i, false, &m_state_in.relative_mouse));
      AddInput(new RelativeMouseAxis(i, true, &m_state_in.relative_mouse));
    }
  }
}

void KeyboardMouse::ChangeWindow(HWND hwnd)
{
  std::lock_guard lock(m_device_mutex);

  HWND root_window = GetAncestor(hwnd, GA_ROOT);
  if (!root_window)
    root_window = hwnd;
  m_window = root_window;

  auto rebind = [root_window](LPDIRECTINPUTDEVICE8 device, std::string_view name) {
    device->Unacquire();
    const HRESULT cooperative_result =
        device->SetCooperativeLevel(root_window, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE);
    const HRESULT acquire_result = SUCCEEDED(cooperative_result) ? device->Acquire() : E_FAIL;
    NOTICE_LOG_FMT(CONTROLLERINTERFACE,
                   "KeyboardMouse rebound foreground {} to hwnd={} (cooperative={}, acquire={})",
                   name, static_cast<void*>(root_window), Common::HRWrap(cooperative_result),
                   Common::HRWrap(acquire_result));
  };

  if (m_keyboard_uses_foreground)
    rebind(m_kb_device, "keyboard");
  if (m_mo_device && m_mouse_uses_foreground)
    rebind(m_mo_device, "mouse");
}

void KeyboardMouse::UpdateCursorInput()
{
  // Get the size of the current window (in my case Rect.top and Rect.left was zero).
  RECT rect;
  GetClientRect(s_hwnd, &rect);

  // Width and height are the size of the rendering window. They could be 0
  const auto win_width = std::max(rect.right - rect.left, 1l);
  const auto win_height = std::max(rect.bottom - rect.top, 1l);

  POINT point = {};
  if (g_controller_interface.IsMouseCenteringRequested() &&
      (Host_RendererHasFocus() || Host_TASInputHasFocus()))
  {
    point.x = win_width / 2;
    point.y = win_height / 2;

    POINT screen_point = point;
    ClientToScreen(s_hwnd, &screen_point);
    SetCursorPos(screen_point.x, screen_point.y);
    g_controller_interface.SetMouseCenteringRequested(false);
  }
  else if (Host_TASInputHasFocus())
  {
    // When a TAS Input window has focus and "Enable Controller Input" is checked most types of
    // input should be read normally as if the render window had focus instead. The cursor is an
    // exception, as otherwise using the mouse to set any control in the TAS Input window will also
    // update the Wii IR value (or any other input controlled by the cursor).

    return;
  }
  else
  {
    GetCursorPos(&point);

    // Get the cursor position relative to the upper left corner of the current window
    // (separate or render to main)
    ScreenToClient(s_hwnd, &point);
  }

  const auto window_scale = g_controller_interface.GetWindowInputScale();

  // Convert the cursor position to a range from -1 to 1.
  m_state_in.cursor.x = (ControlState(point.x) / win_width * 2 - 1) * window_scale.x;
  m_state_in.cursor.y = (ControlState(point.y) / win_height * 2 - 1) * window_scale.y;
}

Core::DeviceRemoval KeyboardMouse::UpdateInput()
{
  std::lock_guard lock(m_device_mutex);

  if (m_mo_device)
  {
    UpdateCursorInput();

    DIMOUSESTATE2 tmp_mouse;

    // if input hasn't been received for a short while, skip a device state
    const DWORD cur_time = GetTickCount();
    if (cur_time - m_last_update > DROP_INPUT_TIME)
    {
      m_state_in.mouse = {};
      m_state_in.relative_mouse = {};
      m_mo_device->GetDeviceState(sizeof(tmp_mouse), &tmp_mouse);
    }

    m_last_update = cur_time;

    const HRESULT mo_hr = m_mo_device->GetDeviceState(sizeof(tmp_mouse), &tmp_mouse);
    if (DIERR_INPUTLOST == mo_hr || DIERR_NOTACQUIRED == mo_hr)
    {
      INFO_LOG_FMT(CONTROLLERINTERFACE, "Mouse device failed to get state");
      if (FAILED(m_mo_device->Acquire()))
        INFO_LOG_FMT(CONTROLLERINTERFACE, "Mouse device failed to re-acquire, we'll retry later");
    }
    else if (SUCCEEDED(mo_hr))
    {
      m_state_in.relative_mouse.Move({tmp_mouse.lX, tmp_mouse.lY, tmp_mouse.lZ});
      m_state_in.relative_mouse.Update();

      // need to smooth out the axes, otherwise it doesn't work for shit
      for (unsigned int i = 0; i < 3; ++i)
        ((&m_state_in.mouse.lX)[i] += (&tmp_mouse.lX)[i]) /= 2;

      std::copy_n(tmp_mouse.rgbButtons, std::size(tmp_mouse.rgbButtons),
                  m_state_in.mouse.rgbButtons);
    }
  }

  HRESULT kb_hr = m_kb_device->GetDeviceState(sizeof(m_state_in.keyboard), &m_state_in.keyboard);
  if (kb_hr == DIERR_INPUTLOST || kb_hr == DIERR_NOTACQUIRED)
  {
    if (SUCCEEDED(m_kb_device->Acquire()))
      kb_hr = m_kb_device->GetDeviceState(sizeof(m_state_in.keyboard), &m_state_in.keyboard);
  }

  if (kb_hr != m_last_keyboard_state_result)
  {
    NOTICE_LOG_FMT(CONTROLLERINTERFACE, "KeyboardMouse state changed: {}", Common::HRWrap(kb_hr));
    m_last_keyboard_state_result = kb_hr;
  }

  if (SUCCEEDED(kb_hr))
  {
    // DirectInput background keyboard access is unavailable on some Windows installations. In
    // that case we use foreground cooperative mode, but some drivers report successful all-zero
    // states even while the render window owns focus. Read the same physical key states through
    // Win32 for this compatibility path. Keeping it foreground-scoped preserves Dolphin's normal
    // focused-input behavior and prevents keys intended for another application from leaking in.
    if (m_keyboard_uses_foreground)
    {
      HWND foreground_window = GetForegroundWindow();
      if (foreground_window && GetAncestor(foreground_window, GA_ROOT) == m_window)
      {
        for (const auto& key : named_keys)
        {
          UINT scan_code = key.code;
          if ((scan_code & 0x80) != 0)
            scan_code = 0xe000 | (scan_code & 0x7f);

          const UINT virtual_key = MapVirtualKeyW(scan_code, MAPVK_VSC_TO_VK_EX);
          if (virtual_key != 0 && (GetAsyncKeyState(static_cast<int>(virtual_key)) & 0x8000) != 0)
            m_state_in.keyboard[key.code] = 0x80;
        }
      }
    }

    const u8 diagnostic_keys =
        (m_state_in.keyboard[DIK_ESCAPE] ? 1 : 0) |
        (m_state_in.keyboard[DIK_T] ? 2 : 0) |
        (m_state_in.keyboard[DIK_RETURN] ? 4 : 0) |
        ((m_state_in.keyboard[DIK_LMENU] || m_state_in.keyboard[DIK_RMENU]) ? 8 : 0) |
        (m_state_in.keyboard[DIK_PRIOR] ? 16 : 0) |
        (m_state_in.keyboard[DIK_NEXT] ? 32 : 0);
    if (diagnostic_keys != m_last_diagnostic_keys)
    {
      NOTICE_LOG_FMT(CONTROLLERINTERFACE,
                     "KeyboardMouse hotkey state: escape={} t={} return={} alt={} page_up={} "
                     "page_down={}",
                     (diagnostic_keys & 1) != 0, (diagnostic_keys & 2) != 0,
                     (diagnostic_keys & 4) != 0, (diagnostic_keys & 8) != 0,
                     (diagnostic_keys & 16) != 0, (diagnostic_keys & 32) != 0);
      m_last_diagnostic_keys = diagnostic_keys;
    }
  }

  return Core::DeviceRemoval::Keep;
}

std::string KeyboardMouse::GetName() const
{
  return "Keyboard Mouse";
}

std::string KeyboardMouse::GetSource() const
{
  return DINPUT_SOURCE_NAME;
}

// Give this device a higher priority to make sure it shows first
int KeyboardMouse::GetSortPriority() const
{
  return DEFAULT_DEVICE_SORT_PRIORITY;
}

bool KeyboardMouse::IsVirtualDevice() const
{
  return true;
}

// names
std::string KeyboardMouse::Key::GetName() const
{
  return named_keys[m_index].name;
}

std::string KeyboardMouse::Button::GetName() const
{
  return std::string("Click ") + char('0' + m_index);
}

std::string KeyboardMouse::Axis::GetName() const
{
  char tmpstr[] = "Axis ..";
  tmpstr[5] = (char)('X' + m_index);
  tmpstr[6] = (m_range < 0 ? '-' : '+');
  return tmpstr;
}

std::string KeyboardMouse::Cursor::GetName() const
{
  char tmpstr[] = "Cursor ..";
  tmpstr[7] = (char)('X' + m_index);
  tmpstr[8] = (m_positive ? '+' : '-');
  return tmpstr;
}

// get/set state
ControlState KeyboardMouse::Key::GetState() const
{
  return (m_key != 0);
}

ControlState KeyboardMouse::Button::GetState() const
{
  return (m_button != 0);
}

ControlState KeyboardMouse::Axis::GetState() const
{
  return ControlState(m_axis) / m_range;
}

ControlState KeyboardMouse::Cursor::GetState() const
{
  return m_axis / (m_positive ? 1.0 : -1.0);
}
}  // namespace ciface::DInput
