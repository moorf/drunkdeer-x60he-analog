if not defined VSCMD_VER (
    echo MSVC not initialized.
    call vcvars64
)
@if exist out rmdir /s /q out
@mkdir out
@cl /Iinclude main.cpp /MD /Fo:out\ /Fe:out\main.exe