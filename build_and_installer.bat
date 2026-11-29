@echo off
setlocal

:: Run from a plain Command Prompt. Qt, Qt Installer Framework and the MinGW toolchain are
:: detected automatically (newest versions under QT_ROOT, default C:\Qt). To force specific
:: paths, set QT_DIR, IFW_DIR or MINGW_COMPILER_DIR before running this script.

:: Project root directory (trim trailing slash)
set "PROJECT_ROOT=%~dp0"
if "%PROJECT_ROOT:~-1%"=="\" set "PROJECT_ROOT=%PROJECT_ROOT:~0,-1%"

set "BUILD_DIR=%PROJECT_ROOT%\build"
set "DEPLOY_DIR=%BUILD_DIR%\deploy"
set "INSTALLER_DIR=%PROJECT_ROOT%\installer-output"
set "APP_VERSION=%~1"
if "%APP_VERSION%"=="" set "APP_VERSION=1.0.0"
:: Clean build directory before starting
if exist "%BUILD_DIR%" rd /s /q "%BUILD_DIR%"

:: Detect Qt (MinGW kit), Qt Installer Framework and MinGW; explicitly set variables win
if not defined QT_ROOT set "QT_ROOT=C:\Qt"
for /f "usebackq tokens=1,* delims==" %%A in (`powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%PROJECT_ROOT%\scripts\find_qt_tools.ps1" -QtRoot "%QT_ROOT%"`) do (
    if not defined %%A set "%%A=%%B"
)
if not exist "%QT_DIR%\bin\windeployqt.exe" (
    echo [Error] Qt MinGW kit not found under %QT_ROOT%. Install Qt for MinGW or set QT_DIR.
    pause
    exit /b 1
)
if not exist "%IFW_DIR%\bin\binarycreator.exe" (
    echo [Error] Qt Installer Framework not found under %QT_ROOT%\Tools. Install it or set IFW_DIR.
    pause
    exit /b 1
)
if not exist "%MINGW_COMPILER_DIR%\g++.exe" (
    echo [Error] MinGW toolchain not found under %QT_ROOT%\Tools. Install it or set MINGW_COMPILER_DIR.
    pause
    exit /b 1
)
echo Using Qt:      %QT_DIR%
echo Using IFW:     %IFW_DIR%
echo Using MinGW:   %MINGW_COMPILER_DIR%

:: Add MinGW to PATH and set make tool
set "PATH=%MINGW_COMPILER_DIR%;%PATH%"
set "MAKE_TOOL=%MINGW_COMPILER_DIR%\mingw32-make.exe"

:: Clean previous build
if exist "%BUILD_DIR%" rd /s /q "%BUILD_DIR%"
mkdir "%BUILD_DIR%"

:: Configure and build
pushd "%BUILD_DIR%"
cmake -G "MinGW Makefiles" ^
      -DCMAKE_BUILD_TYPE=Release ^
      -DCMAKE_C_COMPILER="%MINGW_COMPILER_DIR%\gcc.exe" ^
      -DCMAKE_CXX_COMPILER="%MINGW_COMPILER_DIR%\g++.exe" ^
      -DCMAKE_MAKE_PROGRAM="%MAKE_TOOL%" ^
      -DCMAKE_PREFIX_PATH="%QT_DIR%" ^
      -DDESKTOPLLMHELPER_BUILD_TESTS=OFF ^
      "%PROJECT_ROOT%"
if errorlevel 1 (
    echo [Error] CMake configuration failed.
    pause
    exit /b 1
)
"%MAKE_TOOL%"
if errorlevel 1 (
    echo [Error] Build failed.
    pause
    exit /b 1
)
popd

:: Deploy Qt dependencies
if exist "%DEPLOY_DIR%" rd /s /q "%DEPLOY_DIR%"
mkdir "%DEPLOY_DIR%"

:: Copy main executable into deploy folder
copy /Y "%BUILD_DIR%\DesktopLLMHelper.exe" "%DEPLOY_DIR%\DesktopLLMHelper.exe"

:: Run windeployqt to gather Qt DLLs and plugins
"%QT_DIR%\bin\windeployqt.exe" --release --no-translations --no-opengl-sw "%BUILD_DIR%\DesktopLLMHelper.exe" --dir "%DEPLOY_DIR%"
if errorlevel 1 (
    echo [Error] windeployqt failed. Check QT_DIR path.
    pause
    exit /b 1
)

:: Copy deployed files into installer package data folder
echo Copying deployed files into installer package data folder...
if exist "%PROJECT_ROOT%\installer\packages\com.desktopllmhelper\data" rd /s /q "%PROJECT_ROOT%\installer\packages\com.desktopllmhelper\data"
mkdir "%PROJECT_ROOT%\installer\packages\com.desktopllmhelper\data"
xcopy /Y /E "%DEPLOY_DIR%\*" "%PROJECT_ROOT%\installer\packages\com.desktopllmhelper\data\"

if errorlevel 1 (
    echo [Error] Failed to copy deploy files to installer package data folder.
    pause
    exit /b 1
)

powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%PROJECT_ROOT%\scripts\prepare_installer_metadata.ps1" -Version "%APP_VERSION%"
if errorlevel 1 (
    echo [Error] Failed to prepare installer metadata.
    pause
    exit /b 1
)

:: Verify installer configuration
if not exist "%PROJECT_ROOT%\installer\config\config.xml" (
    echo [Error] Installer config not found: %PROJECT_ROOT%\installer\config\config.xml
    pause
    exit /b 1
)
if not exist "%PROJECT_ROOT%\installer\packages" (
    echo [Error] Installer packages directory not found: %PROJECT_ROOT%\installer\packages
    pause
    exit /b 1
)

:: Create installer
:: Only the installer being rebuilt is replaced; other files in the folder are kept
if not exist "%INSTALLER_DIR%" mkdir "%INSTALLER_DIR%"
if exist "%INSTALLER_DIR%\DesktopLLMHelperInstaller-%APP_VERSION%.exe" del /q "%INSTALLER_DIR%\DesktopLLMHelperInstaller-%APP_VERSION%.exe"
"%IFW_DIR%\bin\binarycreator.exe" ^
    --config "%PROJECT_ROOT%\installer\config\config.xml" ^
    --packages "%PROJECT_ROOT%\installer\packages" ^
    "%INSTALLER_DIR%\DesktopLLMHelperInstaller-%APP_VERSION%.exe"
if errorlevel 1 (
    echo [Error] Installer creation failed.
    pause
    exit /b 1
)

echo.
echo Build, deployment, and installer creation completed successfully!
pause
