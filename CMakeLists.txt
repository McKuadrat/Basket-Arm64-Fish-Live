cmake_minimum_required(VERSION 3.10)
project(basket CXX)
set(CMAKE_CXX_STANDARD 14)

add_library(basket SHARED libbasket.cpp)
target_link_libraries(basket log)

add_library(basketgl2 SHARED libbasketgl2.cpp)
target_link_libraries(basketgl2 log GLESv2)

# Stub: hanya agar System.loadLibrary("basketgl1") berhasil
add_library(basketgl1 SHARED libbasketgl1.cpp)
target_link_libraries(basketgl1 log)

# HP baru (Android 15+) kadang pakai halaman memori 16 KB
foreach(t basket basketgl1 basketgl2)
  target_link_options(${t} PRIVATE -Wl,-z,max-page-size=16384)
endforeach()
