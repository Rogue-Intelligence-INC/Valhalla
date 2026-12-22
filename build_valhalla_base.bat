@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
set "PATH=C:\Users\jouly\.cargo\bin;%PATH%"
set "CUDA_PATH=C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA\v13.4"
set "LIB=C:\Ai\cuda-libx64;%LIB%"
set "CL=/Zc:preprocessor"
set "DOCS_RS=1"
set "PATH=C:\Ai\cuda12-dll;C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA\v13.4\bin\x64;%PATH%"
cd /d C:\Ai\rogue-products\Valhalla
cargo build -p hub-f64 --release --bin valhalla_base
