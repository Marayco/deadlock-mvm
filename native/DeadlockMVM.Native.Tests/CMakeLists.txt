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

add_executable(DeadlockMVM.Menu.Tests menu_ui_tests.cpp ../DeadlockMVM.Native/smvm_ui.cpp ../DeadlockMVM.Native/smvm_theme.cpp)
target_include_directories(DeadlockMVM.Menu.Tests PRIVATE ../DeadlockMVM.Native)
target_compile_options(DeadlockMVM.Menu.Tests PRIVATE /W4 /WX /EHsc)
target_link_libraries(DeadlockMVM.Menu.Tests PRIVATE imgui D3D11 D3DCompiler)
add_test(NAME DeadlockMVM.Menu.Tests COMMAND DeadlockMVM.Menu.Tests)
