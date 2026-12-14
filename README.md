# shadowhook-static

Lightweight static/object CMake packaging of [ByteDance ShadowHook](https://github.com/bytedance/android-inline-hook) (`v2.0.1`) for Android native C/C++ payloads (without Gradle, JNI, or `libshadowhook.so`).

## Upstream Origin

- Upstream: `bytedance/android-inline-hook` tag `v2.0.1`
- Archive: `https://github.com/bytedance/android-inline-hook/archive/refs/tags/v2.0.1.tar.gz`
- SHA-256: `77B954483CEE4EEAD5F2AB4571B19D00C5BFA6DB1B656E62A3DC7C136A14AEDB`
- `cpp/` is imported directly from `shadowhook/src/main/cpp/` (upstream `cpp/CMakeLists.txt` replaced by the root `CMakeLists.txt`).

## Patches on Top of Upstream `v2.0.1`

All C source modifications are kept minimal and isolated above the verbatim upstream import:

1. **`cpp/shadowhook.c` (`SHADOWHOOK_STATIC_NO_LINKER_MONITOR`)**: Skips `sh_linker_init()` and `sh_task_init()` when enabled (default `ON`). Those routines `dlopen("libshadowhook_nothing.so")`, which does not exist in static builds and is unnecessary when hooking already-mapped libraries by address.
2. **`cpp/sh_island.c` (`SHADOWHOOK_STATIC_NO_ELF_GAP`)**: Disables ELF-gap island fallback when enabled (default `OFF`), forcing hook islands to allocate only from owned anonymous mappings.
3. **`cpp/common/sh_trampo.c` + `cpp/common/sh_trampo_maps.h` (`SHADOWHOOK_STATIC_SCAN_MAPS_FOR_ISLAND`)**: When allocating bounded anonymous trampoline/island pages (`[range_low, range_high]`), scans `/proc/self/maps` for free page gaps closest to the target range midpoint and passes them as non-fixed `mmap()` hints before falling back to upstream's single `range_low` hint. This avoids ASLR-dependent `Alloc island for exit/enter failed` (`errno=40/41`) when the single `range_low` address is already occupied, without using `MAP_FIXED` or ELF-gap overwrites.
4. **`cpp/common/bytesig.c`**: Checks `SIG_DFL` and `SIG_IGN` before `SA_SIGINFO` when chaining signals. For `SIG_DFL`, restores the prior action and re-delivers the signal to the same thread via `tgkill` while leaving the interrupted signal mask intact.

## CMake Usage

Add this repository as a Git submodule and include it via `add_subdirectory`:

```cmake
set(SHADOWHOOK_STATIC_NO_LINKER_MONITOR ON CACHE BOOL "" FORCE)
set(SHADOWHOOK_STATIC_NO_ELF_GAP ON CACHE BOOL "" FORCE)
add_subdirectory(third_party/shadowhook)

# Option 1: OBJECT library (guarantees sh_errno_ctor runs first in .init_array)
add_library(my_payload SHARED
    $<TARGET_OBJECTS:shadowhook_obj>
    src/my_payload.cpp)
target_include_directories(my_payload PRIVATE $<TARGET_PROPERTY:shadowhook::obj,INTERFACE_INCLUDE_DIRECTORIES>)
target_link_libraries(my_payload PRIVATE shadowhook::xdl_headers log dl)

# Option 2: STATIC library
add_library(my_lib SHARED src/my_lib.c)
target_link_libraries(my_lib PRIVATE shadowhook::static shadowhook::xdl_headers log dl)
```

### CMake Options

| Option | Default | Description |
|---|---:|---|
| `SHADOWHOOK_STATIC_NO_LINKER_MONITOR` | `ON` | Skip `sh_linker_init()` / `sh_task_init()` |
| `SHADOWHOOK_STATIC_NO_ELF_GAP` | `OFF` | Disable ELF-gap island fallback |
| `SHADOWHOOK_STATIC_SCAN_MAPS_FOR_ISLAND` | `ON` | Scan `/proc/self/maps` free gaps for bounded anonymous island allocation |
| `SHADOWHOOK_STATIC_TRY_HOOK_WITHOUT_ISLAND` | `OFF` | Define `SH_CONFIG_TRY_HOOK_WITHOUT_ISLAND` |
| `SHADOWHOOK_STATIC_TRY_WITH_EXIT` | `OFF` | Define `SH_CONFIG_TRY_WITH_EXIT=1` |
| `SHADOWHOOK_STATIC_DETECT_HOOK_LOOP` | `ON` | Set `OFF` to define `SH_CONFIG_DETECT_HOOK_LOOP=0` |
| `SHADOWHOOK_STATIC_HIDDEN_VISIBILITY` | `ON` | Compile with `-fvisibility=hidden` |
| `SHADOWHOOK_STATIC_OPT_FLAG` | `-Os` | Optimization flag (`-Os`, `-O2`, etc.) |

## Licenses

ShadowHook and its bundled third-party components retain their original licenses:
- **ShadowHook**: MIT ([LICENSE](LICENSE))
- **xDL**: MIT ([cpp/third_party/xdl/LICENSE](cpp/third_party/xdl/LICENSE))
- **linux-syscall-support**: BSD-3-Clause ([cpp/third_party/lss/LICENSE](cpp/third_party/lss/LICENSE))
- **BSD `queue.h` / `tree.h`**: BSD-2-Clause / BSD-3-Clause (preserved in file headers)
