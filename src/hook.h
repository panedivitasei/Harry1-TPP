#pragma once

#include <windows.h>

#include <initializer_list>

namespace hook {

// Overwrites code bytes that match `expected`.
bool Patch(uintptr_t address, std::initializer_list<BYTE> expected, std::initializer_list<BYTE> replacement);

// Redirects the call at `site` to the detour.
bool Call(uintptr_t site, uintptr_t expected, void* detour);

// Replaces a stored function pointer that matches `expected`.
bool Pointer(uintptr_t slot, uintptr_t expected, void* detour);

// Replaces a vtable entry.
void* Vtable(void* object, int index, void* detour);

// Replaces a function in the module's import table.
void* Import(HMODULE module, const char* dll, const char* function, void* detour);

template <class Fn>
void Import(HMODULE module, const char* dll, const char* function, Fn detour, Fn& original) {
  original = reinterpret_cast<Fn>(Import(module, dll, function, reinterpret_cast<void*>(detour)));
}

template <class Fn>
void Vtable(void* object, int index, Fn detour, Fn& original) {
  if (!original) original = reinterpret_cast<Fn>(Vtable(object, index, reinterpret_cast<void*>(detour)));
}

}  // namespace hook
