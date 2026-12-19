$ErrorActionPreference = "Stop"

New-Item -ItemType Directory -Force -Path "Basic256" | Out-Null
Set-Content -Path "Basic256\basic256.bat" -Value "@echo off`r`nset QT_OPENGL=desktop`r`nstart basic256.exe"

Copy-Item build\Release\basic256.exe Basic256\
Copy-Item README.md                  Basic256\
Copy-Item Basic256-IDE.png,Basic256-CLI.png,Basic256-Web.png,Basic256-Web_GraphicsOnly.png Basic256\

Copy-Item -Path "Examples" -Destination "Basic256\Examples" -Recurse -Force
# the TestSuite has just run here and its MKDIR test leaves an empty
# filegatesub behind, which it has no way to remove; removing it from the
# checkout keeps it out of the installer as well, which copies TestSuite later
Remove-Item -Path "TestSuite\filegatesub" -Recurse -Force -ErrorAction SilentlyContinue
Copy-Item -Path "TestSuite" -Destination "Basic256\TestSuite" -Recurse -Force
# Bundled module library, beside the exe so include "math.kbs" resolves
Copy-Item -Path "Modules" -Destination "Basic256\Modules" -Recurse -Force

& "$env:QT_DIR\bin\windeployqt.exe" `
  --dir Basic256 `
  --multimedia `
  --no-translations `
  Basic256\basic256.exe

# IMGLOAD and SPRITELOAD read GIFs through Qt's gif plugin. The TestSuite gate
# in CI runs the unpackaged build, which finds Qt's own copy, so only this
# check notices a package without it. The installer takes Basic256\ as it is.
if (-not (Test-Path "Basic256\imageformats\qgif.dll")) {
    throw "imageformats\qgif.dll is missing from the package"
}

if (-not (Test-Path "Basic256\Translations")) {
    New-Item -ItemType Directory -Path "Basic256\Translations" | Out-Null
}

if (Test-Path "build\basic256_en.qm") {
    Copy-Item "build\*.qm" "Basic256\Translations\" -Force
} elseif (Test-Path "Translations") {
    Copy-Item "Translations\*.qm" "Basic256\Translations\" -Force
}

Remove-Item "Basic256\libGLESv2.dll", "Basic256\libEGL.dll", "Basic256\opengl32sw.dll" -ErrorAction SilentlyContinue
Copy-Item "$env:QT_DIR\bin\Qt6OpenGL.dll" Basic256\ -Force
Copy-Item "$env:QT_DIR\bin\Qt6MultimediaWidgets.dll" Basic256\ -Force
Copy-Item "$env:QT_DIR\bin\Qt6PrintSupport.dll" Basic256\ -Force

Compress-Archive -Path Basic256 -DestinationPath $env:ARTIFACT_NAME
