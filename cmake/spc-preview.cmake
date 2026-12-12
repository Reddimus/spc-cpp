include(FetchContent)
set(SPC_PREVIEW_SHA 0d4f198ab96bba36cbe6df7452eb11c022bc6b3a)
FetchContent_Declare(spc_cpp
    URL https://github.com/Reddimus/spc-cpp/archive/${SPC_PREVIEW_SHA}.tar.gz
    URL_HASH SHA256=549a7019aa4c9294f907f6c0439ed13e0a604ab9f1ff8bd8fc5e28cc9e003c1a
)
FetchContent_MakeAvailable(spc_cpp)
