// WASI SDK's static libc++abi calls this on fatal C++ runtime errors. A
// sandboxed animation has no stderr: preserve termination as a WASM trap.
#if defined(__wasm32__)
#include <__verbose_abort>

// Precompiled libc++ code does not see the guest's _LIBCPP_VERBOSE_ABORT
// macro. Keep its out-of-line failure path inside the same no-I/O ABI.
_LIBCPP_BEGIN_NAMESPACE_STD
void __libcpp_verbose_abort([[maybe_unused]] const char *format, ...) {
    __builtin_trap();
}
_LIBCPP_END_NAMESPACE_STD

extern "C" [[noreturn]] void abort_message([[maybe_unused]] const char *format, ...) {
    __builtin_trap();
}
#endif
