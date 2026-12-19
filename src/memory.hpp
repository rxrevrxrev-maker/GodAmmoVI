#pragma once

#include <Windows.h>

#include <cstddef>
#include <cstdint>

namespace godammo::mem {

struct ImageInfo {
    uintptr_t base = 0;
    size_t size = 0;
    uintptr_t text_base = 0;
    size_t text_size = 0;
    uintptr_t pdata_base = 0;
    size_t pdata_size = 0;
    DWORD timestamp = 0;
};

struct NativeTarget {
    uint64_t hash = 0;
    uintptr_t address = 0;
};

// Finds the mapped GTA VI Xbox Series 1.0.2.1 PE64 image inside the host process (vodka.exe).
bool find_scarlett_image(ImageInfo& out) noexcept;

// Safe memory helpers (VirtualQuery + SEH __try/__except).
bool is_canonical_ptr(uintptr_t addr) noexcept;
bool is_readable(uintptr_t addr, size_t len) noexcept;
bool safe_read(uintptr_t addr, void* dst, size_t len) noexcept;

template <typename T>
bool read_val(uintptr_t addr, T& out) noexcept {
    return safe_read(addr, &out, sizeof(T));
}

// Wildcarded AOB pattern scanner inside executable image range.
// Format: "41 57 41 56 ? ? 53"
// Returns 0 if not found (or if require_unique && matches != 1).
uintptr_t scan_pattern(uintptr_t start, size_t size, const char* pattern,
                       bool require_unique = true, int* out_hits = nullptr) noexcept;

// Walks PE64 .pdata exception table and resolves self-identifying GTA VI native stubs
// by matching the embedded 64-bit hash inside each stub's arg_count < 0 branch.
// Returns the number of requested targets resolved.
uint32_t scan_native_handlers_pdata(const ImageInfo& img, NativeTarget* targets,
                                    size_t target_count, uint32_t* out_total_stubs = nullptr) noexcept;

// 12-byte absolute inline detour (mov rax, imm64; jmp rax) with rel32-free trampoline.
// Replaces exactly 12 whole position-independent prologue bytes.
class InlineHook12 {
public:
    InlineHook12() = default;
    ~InlineHook12();

    InlineHook12(const InlineHook12&) = delete;
    InlineHook12& operator=(const InlineHook12&) = delete;

    bool install(uintptr_t target, void* detour, const uint8_t expected_prologue[12]) noexcept;
    void uninstall() noexcept;

    bool installed() const noexcept { return installed_; }
    void* trampoline() const noexcept { return trampoline_; }

private:
    uintptr_t target_ = 0;
    void* trampoline_ = nullptr;
    uint8_t saved_[12]{};
    bool installed_ = false;
};

} // namespace godammo::mem
