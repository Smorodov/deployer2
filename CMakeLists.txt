cmake_minimum_required(VERSION 3.10)
project(Deployer)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Для MinGW особые настройки
if(MINGW)
    # Отключаем проверку ABI которая вызывает проблемы
    set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
endif()

# Проверка наличия filesystem через компиляцию тестовой программы
include(CheckCXXSourceCompiles)

check_cxx_source_compiles(
"
#include <filesystem>
int main() {
    std::filesystem::path p(\"test\");
    return 0;
}
"
HAVE_FILESYSTEM
)

if(HAVE_FILESYSTEM)
    add_executable(deployer deployer.cpp)
    add_executable(dpl_creator dpl_creator.cpp)
target_include_directories(deployer PRIVATE "diff-match-patch-cpp-stl")
    
    # Для разных компиляторов разные флаги линковки
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        # Пробуем разные варианты линковки
        target_link_libraries(deployer PRIVATE stdc++fs)
        target_link_libraries(dpl_creator PRIVATE stdc++fs)
        
        # Для новых версий GCC (9+) может не требоваться отдельная линковка
        # Но добавляем опцию на всякий случай
        target_compile_options(deployer PRIVATE -std=c++17)
        target_compile_options(dpl_creator PRIVATE -std=c++17)
    endif()
    
    # Для MSVC дополнительная линковка не требуется
    
    message(STATUS "✓ std::filesystem найден")
else()
    # Если не нашли, пробуем альтернативный подход для MinGW
    message(STATUS "Пробуем альтернативный подход для MinGW...")
    
    add_executable(deployer deployer.cpp)
    add_executable(dpl_creator dpl_creator.cpp)
    
    if(MINGW)
        # Для MinGW пробуем принудительно подключить
        target_link_libraries(deployer PRIVATE stdc++fs)
        target_link_libraries(dpl_creator PRIVATE stdc++fs)
        target_compile_options(deployer PRIVATE -std=c++17)
        target_compile_options(dpl_creator PRIVATE -std=c++17)
        
        # Дополнительная проверка
        message(STATUS "⚠ Принудительно включаем std::filesystem для MinGW")
    else()
        message(FATAL_ERROR "std::filesystem не поддерживается компилятором")
    endif()
endif()

# Опционально: установка
install(TARGETS deployer dpl_creator RUNTIME DESTINATION bin)

# Вывод информации о компиляции
message(STATUS "Компилятор: ${CMAKE_CXX_COMPILER_ID}")
message(STATUS "Версия: ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "Режим: ${CMAKE_BUILD_TYPE}")