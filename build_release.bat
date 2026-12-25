@echo off
setlocal EnableExtensions EnableDelayedExpansion
rem ============================================================================
rem  miniSoftRender - local release build / package / publish  (Windows x64)
rem
rem  Zero Python dependency: only CMake >= 3.20, git and git (optional) gh CLI.
rem  Usage:
rem    build_release.bat                  build Release, package, generate manifest
rem    build_release.bat --publish        same as above + create/upload GitHub Release
rem    build_release.bat --skip-build     package existing bin\WindowsReleasex64 only
rem    build_release.bat --notes-only     only generate version + release notes
rem    build_release.bat --version v0.2.0 override semantic version
rem    build_release.bat --from-tag v0.1.0 count commits after an explicit tag
rem    build_release.bat --repo owner/repo override GitHub repository for manifest
rem    build_release.bat --jobs 4         parallel build jobs (default: min(CPUs,8))
rem ============================================================================
chcp 65001 >nul 2>&1

set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"
cd /d "%ROOT%" || exit /b 1

set "PUBLISH=0"
set "SKIP_BUILD=0"
set "NOTES_ONLY=0"
set "JOBS=0"
set "VERSION_ARG="
set "FROM_TAG_ARG="
set "REPO_ARG="

:parse_args
if "%~1"=="" goto :parsed_args
if /i "%~1"=="--publish" (
    set "PUBLISH=1"
    shift
    goto :parse_args
)
if /i "%~1"=="--skip-build" (
    set "SKIP_BUILD=1"
    shift
    goto :parse_args
)
if /i "%~1"=="--notes-only" (
    set "NOTES_ONLY=1"
    shift
    goto :parse_args
)
if /i "%~1"=="--help" (
    goto :usage
)
if /i "%~1"=="-h" (
    goto :usage
)
if /i "%~1"=="--version" (
    if "%~2"=="" (
        echo [ERROR] --version requires a value
        exit /b 1
    )
    set "VERSION_ARG=%~2"
    shift
    shift
    goto :parse_args
)
if /i "%~1"=="--from-tag" (
    if "%~2"=="" (
        echo [ERROR] --from-tag requires a value
        exit /b 1
    )
    set "FROM_TAG_ARG=%~2"
    shift
    shift
    goto :parse_args
)
if /i "%~1"=="--repo" (
    if "%~2"=="" (
        echo [ERROR] --repo requires a value
        exit /b 1
    )
    set "REPO_ARG=%~2"
    shift
    shift
    goto :parse_args
)
if /i "%~1"=="--jobs" (
    if "%~2"=="" (
        echo [ERROR] --jobs requires a value
        exit /b 1
    )
    set "JOBS=%~2"
    shift
    shift
    goto :parse_args
)
echo [ERROR] Unknown option: %~1
goto :usage

:parsed_args
if "%JOBS%"=="0" (
    set "JOBS=%NUMBER_OF_PROCESSORS%"
    if "!JOBS!"=="" set "JOBS=4"
    if !JOBS! GTR 8 set "JOBS=8"
)

set "RELEASE_DIR=out\release"
set "PACKAGE_DIR=%RELEASE_DIR%\packages"
set "NOTES_FILE=%RELEASE_DIR%\RELEASE_NOTES.md"
set "CHANGELOG_FILE=%RELEASE_DIR%\CHANGELOG.md"
set "VERSION_FILE=%RELEASE_DIR%\version.env"
set "COMMITS_FILE=%RELEASE_DIR%\commits.txt"
set "HTML_FILE=%RELEASE_DIR%\CHANGELOG.html"
set "SOURCE_HTML=docs\CHANGELOG.html"
set "MANIFEST_FILE=%RELEASE_DIR%\manifest.json"
set "BIN_DIR=bin\WindowsReleasex64"
set "DATA_DIR=bin\data"
set "BUILD_DIR=out\build\local-release"
set "REPO=zhanglitong/miniSoftRender"
if not "%REPO_ARG%"=="" set "REPO=%REPO_ARG%"

echo === miniSoftRender local release (Windows x64) ===
echo Root: %ROOT%

where cmake >nul 2>&1
if errorlevel 1 (
    echo [ERROR] cmake not found in PATH
    exit /b 1
)
where git >nul 2>&1
if errorlevel 1 (
    echo [ERROR] git not found in PATH
    exit /b 1
)

if not exist "%RELEASE_DIR%" mkdir "%RELEASE_DIR%"
if not exist "%PACKAGE_DIR%" mkdir "%PACKAGE_DIR%"

rem ---- 1. Version + release notes from git commits --------------------------
set "NOTES_ARGS=-DREPO_ROOT=. -DNOTES_FILE=%NOTES_FILE% -DCHANGELOG_FILE=%CHANGELOG_FILE% -DVERSION_FILE=%VERSION_FILE% -DCOMMITS_FILE=%COMMITS_FILE%"
if not "%VERSION_ARG%"=="" set "NOTES_ARGS=%NOTES_ARGS% -DVERSION=%VERSION_ARG%"
if not "%FROM_TAG_ARG%"=="" set "NOTES_ARGS=%NOTES_ARGS% -DFROM_TAG=%FROM_TAG_ARG%"

cmake %NOTES_ARGS% -P scripts\release_notes.cmake
if errorlevel 1 (
    echo [ERROR] Failed to generate release notes ^(no new commits since last tag?^)
    exit /b 1
)

set "VERSION="
set "DISPLAY_VERSION="
set "RELEASE_DATE="
for /f "usebackq tokens=1,* delims==" %%A in ("%VERSION_FILE%") do (
    if /i "%%A"=="version" set "VERSION=%%B"
    if /i "%%A"=="display_version" set "DISPLAY_VERSION=%%B"
    if /i "%%A"=="date" set "RELEASE_DATE=%%B"
)
if "%VERSION%"=="" (
    echo [ERROR] Cannot read version from %VERSION_FILE%
    exit /b 1
)
if "%DISPLAY_VERSION%"=="" set "DISPLAY_VERSION=%VERSION%"
echo Version: %VERSION% ^(display: %DISPLAY_VERSION%^)

if "%NOTES_ONLY%"=="1" goto :done

rem ---- 2. Configure + build Release ----------------------------------------
if "%SKIP_BUILD%"=="0" (
    cmake -S . -B "%BUILD_DIR%" -G "Visual Studio 17 2022" -A x64 -DCMAKE_BUILD_TYPE=Release -DFE_ENABLE_WEBGPU=ON -DFE_BUILD_WINDOWS_TOOLS=ON
    if errorlevel 1 exit /b 1
    rem tool.resource.cc generates .fers and built-in shaders; must precede core
    cmake --build "%BUILD_DIR%" --config Release --target tool.resource.cc
    if errorlevel 1 exit /b 1
    cmake --build "%BUILD_DIR%" --config Release --parallel %JOBS% --target core rs.vulkan rs.software rs.webgpu FEPKUNPack license.launcher FESceneEditor tool.viewer tool.optimize tool.convert tool.project.stats tool.las2pco
    if errorlevel 1 exit /b 1
)

if not exist "%BIN_DIR%" (
    echo [ERROR] Output directory not found: %BIN_DIR%
    exit /b 1
)

rem ---- 3. Package + manifest -----------------------------------------------
set "PACKAGE=%PACKAGE_DIR%\miniSoftRender-%VERSION%-win64.zip"
cmake "-DBIN_DIR=%BIN_DIR%" "-DDATA_DIR=%DATA_DIR%" "-DOUTPUT=%PACKAGE%" -P scripts\package_release.cmake
if errorlevel 1 exit /b 1

cmake "-DVERSION=%VERSION%" "-DNOTES_FILE=%NOTES_FILE%" "-DPACKAGE_DIR=%PACKAGE_DIR%" "-DOUTPUT=%MANIFEST_FILE%" "-DREPO=%REPO%" -P scripts\build_manifest.cmake
if errorlevel 1 exit /b 1

rem ---- 4. Append HTML changelog (new version on top, collapsible) ----------
cmake "-DVERSION=%VERSION%" "-DDISPLAY_VERSION=%DISPLAY_VERSION%" "-DDATE=%RELEASE_DATE%" "-DCOMMITS_FILE=%COMMITS_FILE%" "-DSOURCE_HTML=%SOURCE_HTML%" "-DOUTPUT_HTML=%HTML_FILE%" -P scripts\changelog_html.cmake
if errorlevel 1 exit /b 1

rem ---- 5. Optional publish to GitHub Releases ------------------------------
if "%PUBLISH%"=="1" (
    where gh >nul 2>&1
    if errorlevel 1 (
        echo [ERROR] gh CLI not found. Install GitHub CLI and run: gh auth login
        exit /b 1
    )
    gh release view "%VERSION%" >nul 2>&1
    if errorlevel 1 (
        gh release create "%VERSION%" "%PACKAGE%" "%CHANGELOG_FILE%" "%HTML_FILE%" "%MANIFEST_FILE%" --title "miniSoftRender %VERSION%" --notes-file "%NOTES_FILE%"
    ) else (
        gh release upload "%VERSION%" "%PACKAGE%" "%CHANGELOG_FILE%" "%HTML_FILE%" "%MANIFEST_FILE%" --clobber
    )
    if errorlevel 1 (
        echo [ERROR] GitHub release publish failed
        exit /b 1
    )
    echo Published release: %VERSION%
)

:done
echo === Done. Output: %RELEASE_DIR% ===
echo Package : %PACKAGE%
echo Manifest: %MANIFEST_FILE%
exit /b 0

:usage
echo Usage: build_release.bat [options]
echo   --publish           create or update GitHub Release ^(requires gh auth login^)
echo   --skip-build        package existing bin\WindowsReleasex64 only
echo   --notes-only        only generate version / RELEASE_NOTES.md / CHANGELOG.md
echo   --version vX.Y.Z    override auto-computed semantic version
echo   --from-tag TAG      start commit range from TAG instead of latest v* tag
echo   --repo owner/repo   GitHub repository used for manifest download URLs
echo   --jobs N            parallel build jobs ^(default: min^(CPUs,8^)^)
echo   --help              show this help
exit /b 1
