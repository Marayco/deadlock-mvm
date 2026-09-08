add_executable(DeadlockMVM.Native.Tests
    tests.cpp
    ../DeadlockMVM.Native/npc_healthbar_hook.cpp
    ../DeadlockMVM.Native/pattern_scan.cpp
    ../DeadlockMVM.Native/smvm_theme.cpp
    ../DeadlockMVM.Native/tower_fade_override.cpp
    ../DeadlockMVM.Native/tower_outline_hook.cpp
)

target_include_directories(DeadlockMVM.Native.Tests PRIVATE ../DeadlockMVM.Native)
target_compile_definitions(DeadlockMVM.Native.Tests PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
)
target_compile_options(DeadlockMVM.Native.Tests PRIVATE /W4 /WX /permissive- /EHsc)
target_link_libraries(DeadlockMVM.Native.Tests PRIVATE imgui libgmavi)

add_test(NAME DeadlockMVM.Native.Tests COMMAND DeadlockMVM.Native.Tests)
