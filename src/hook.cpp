#include "hook.h"

#include <cstdint>
#include <cstring>

namespace hook {
namespace {

void* Exchange(void** slot, void* value) {
  DWORD protect;
  VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &protect);
  void* previous = *slot;
  *slot = value;
  VirtualProtect(slot, sizeof(*slot), protect, &protect);
  return previous;
}

void WriteCode(void* address, const void* bytes, size_t size) {
  DWORD protect;
  VirtualProtect(address, size, PAGE_EXECUTE_READWRITE, &protect);
  memcpy(address, bytes, size);
  VirtualProtect(address, size, protect, &protect);
  FlushInstructionCache(GetCurrentProcess(), address, size);
}

// Hooked calls go through jump stubs near the exe.
constexpr size_t kStubSize = 16;
BYTE* stubs;
size_t stubsUsed;

BYTE* Stub(uintptr_t site, void* target) {
  if (!stubs) {
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    uintptr_t step = info.dwAllocationGranularity;
    uintptr_t low = site > 0x7FF00000 ? site - 0x7FF00000 : step;
    for (uintptr_t at = (site & ~(step - 1)) - step; at > low && !stubs; at -= step)
      stubs = static_cast<BYTE*>(VirtualAlloc(reinterpret_cast<void*>(at), info.dwPageSize,
                                              MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    if (!stubs) return nullptr;
  }
  if (stubsUsed + kStubSize > 4096) return nullptr;
  BYTE* stub = stubs + stubsUsed;
  stubsUsed += kStubSize;
  const BYTE jump[6] = {0xFF, 0x25, 0x00, 0x00, 0x00, 0x00};  // jmp qword ptr [rip+0]
  memcpy(stub, jump, sizeof(jump));
  memcpy(stub + sizeof(jump), &target, sizeof(target));
  FlushInstructionCache(GetCurrentProcess(), stub, kStubSize);
  return stub;
}

}  // namespace

bool Patch(uintptr_t address, std::initializer_list<BYTE> expected, std::initializer_list<BYTE> replacement) {
  auto at = reinterpret_cast<BYTE*>(address);
  if (expected.size() != replacement.size() || memcmp(at, expected.begin(), expected.size()) != 0) return false;
  WriteCode(at, replacement.begin(), replacement.size());
  return true;
}

bool Call(uintptr_t site, uintptr_t expected, void* detour) {
  auto at = reinterpret_cast<BYTE*>(site);
  intptr_t next = static_cast<intptr_t>(site) + 5;
  int32_t rel;
  memcpy(&rel, at + 1, sizeof(rel));
  if (at[0] != 0xE8 || next + rel != static_cast<intptr_t>(expected)) return false;
  BYTE* stub = Stub(site, detour);
  if (!stub) return false;
  intptr_t distance = reinterpret_cast<intptr_t>(stub) - next;
  if (distance != static_cast<int32_t>(distance)) return false;
  rel = static_cast<int32_t>(distance);
  WriteCode(at + 1, &rel, sizeof(rel));
  return true;
}

bool Pointer(uintptr_t slot, uintptr_t expected, void* detour) {
  auto at = reinterpret_cast<void**>(slot);
  if (reinterpret_cast<uintptr_t>(*at) != expected) return false;
  Exchange(at, detour);
  return true;
}

void* Vtable(void* object, int index, void* detour) {
  void** table = *static_cast<void***>(object);
  return Exchange(&table[index], detour);
}

void* Import(HMODULE module, const char* dll, const char* function, void* detour) {
  auto base = reinterpret_cast<BYTE*>(module);
  auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
  auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
  auto& imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
  if (!imports.VirtualAddress) return nullptr;
  auto descriptor = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + imports.VirtualAddress);
  for (; descriptor->Name; ++descriptor) {
    if (_stricmp(reinterpret_cast<const char*>(base + descriptor->Name), dll) != 0) continue;
    if (!descriptor->OriginalFirstThunk) return nullptr;  // Bound imports have no names.
    auto lookup = reinterpret_cast<IMAGE_THUNK_DATA*>(base + descriptor->OriginalFirstThunk);
    auto address = reinterpret_cast<IMAGE_THUNK_DATA*>(base + descriptor->FirstThunk);
    for (; lookup->u1.AddressOfData; ++lookup, ++address) {
      if (IMAGE_SNAP_BY_ORDINAL(lookup->u1.Ordinal)) continue;
      auto entry = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + lookup->u1.AddressOfData);
      if (strcmp(entry->Name, function) == 0) return Exchange(reinterpret_cast<void**>(&address->u1.Function), detour);
    }
  }
  return nullptr;
}

}  // namespace hook
