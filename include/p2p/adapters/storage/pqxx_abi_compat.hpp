#pragma once

// Ubuntu 24.04 libpqxx 7.8.1 (libpqxx-7.8t64) собран с C++17, проект — с C++20.
// В 7.8.1 pqxx_have_source_location выбирается в заголовке по
// __cpp_lib_source_location, поэтому C++20-код ожидает конструкторы
// исключений pqxx с std::source_location, которых нет в libpqxx.so.
// Фиксируем C++17-ABI заголовков libpqxx под упакованную библиотеку.
#include <source_location>
#include <version>

#undef __cpp_lib_source_location
