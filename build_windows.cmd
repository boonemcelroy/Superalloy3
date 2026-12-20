@echo off
rem ============================================================================
rem  Superalloy 3 - Windows build (Visual Studio 2026, x64, Release)
rem
rem  Builds the VST3 (plus AAX when AAX_SDK is set), then tests what it built:
rem    verifySuperalloy3     engine harness     must print RESULT: ALL TESTS PASSED
rem    hostcheckSuperalloy3  loads the built VST3 in JUCE's VST3 host and drives
rem                          it the way a DAW does: ALL CHECKS PASSED
rem    pluginval             strictness 10, 44.1 to 352.8 kHz, blocks 1 to 4096
rem                          (runs only if pluginval.exe is found)
rem  Reports are written to reports\windows\.  Nothing is installed unless asked,
rem  and nothing is installed if any check fails.
rem
rem  Usage - from the repository folder, or double-click:
rem    build_windows.cmd                build and test
rem    build_windows.cmd install        build, test, then copy the VST3 to
rem                                     C:\Program Files\Common Files\VST3
rem                                     (needs an Administrator command prompt)
rem    build_windows.cmd clean          delete build-win first (fresh configure)
rem    build_windows.cmd nohostcheck    skip the host check
rem    build_windows.cmd nopluginval    skip pluginval
rem  Options combine in any order, e.g.  build_windows.cmd clean install
rem
rem  Settings - set before running to override the defaults:
rem    JUCE_DIR    your JUCE 9 checkout          default C:\Dev\JUCE
rem                set JUCE_DIR=fetch            download JUCE 9.0.6 (needs git)
rem    AAX_SDK     Avid AAX SDK folder           default none (VST3 only)
rem    PLUGINVAL   full path to pluginval.exe    default: PATH, then
rem                                              C:\Dev\pluginval\pluginval.exe
rem ============================================================================
setlocal EnableExtensions DisableDelayedExpansion

rem ---------------------------------------------------------------- options
set "DO_CLEAN=0"
set "DO_INSTALL=0"
set "DO_HOSTCHECK=1"
set "DO_PLUGINVAL=1"
set "BADARG="
if "%~1"=="/?" goto :usage
for %%A in (%*) do (
    if /i "%%~A"=="clean" (
        set "DO_CLEAN=1"
    ) else if /i "%%~A"=="install" (
        set "DO_INSTALL=1"
    ) else if /i "%%~A"=="nohostcheck" (
        set "DO_HOSTCHECK=0"
    ) else if /i "%%~A"=="nopluginval" (
        set "DO_PLUGINVAL=0"
    ) else if /i "%%~A"=="help" (
        goto :usage
    ) else (
        set "BADARG=%%~A"
    )
)
if defined BADARG goto :badarg

rem ---------------------------------------------------------------- paths
set "SRC=%~dp0"
set "SRC=%SRC:~0,-1%"
set "BUILD=%SRC%\build-win"
set "REPORTS=%SRC%\reports\windows"
set "CONFIG=Release"
set "VST3_NAME=Superalloy 3.vst3"
set "VST3_OUT=%BUILD%\Superalloy3_artefacts\%CONFIG%\VST3\%VST3_NAME%"
set "VST3_BIN=Contents\x86_64-win\%VST3_NAME%"
set "AAX_OUT=%BUILD%\Superalloy3_artefacts\%CONFIG%\AAX\Superalloy 3.aaxplugin"
set "VERIFY_EXE=%BUILD%\%CONFIG%\verifySuperalloy3.exe"
set "HOSTCHECK_EXE=%BUILD%\hostcheckSuperalloy3_artefacts\%CONFIG%\hostcheckSuperalloy3.exe"
set "VST3_DEST=%CommonProgramW6432%\VST3"
if not defined CommonProgramW6432 set "VST3_DEST=%CommonProgramFiles%\VST3"
set "TMPF=%TEMP%\superalloy3_build_%RANDOM%.tmp"
if not defined JUCE_DIR set "JUCE_DIR=C:\Dev\JUCE"

rem ------------------------------------------------- stage results (summary)
set "S_TOOLS=not run"
set "S_CONF=not run"
set "S_BUILD=not run"
set "S_VERIFY=not run"
set "S_HOST=not run"
set "S_PV=not run"
set "S_INSTALL=not requested"
if "%DO_INSTALL%"=="1" set "S_INSTALL=not run"
set "FAILMSG="
set "EXITCODE=0"

rem ---- double-clicked from Explorer? then keep the window open at the end
set "INTERACTIVE=0"
setlocal EnableDelayedExpansion
> "%TMPF%" echo(!cmdcmdline!
endlocal
findstr /I /C:"%~nx0" "%TMPF%" >nul 2>&1 && set "INTERACTIVE=1"

rem ---- UTF-8 console for the reports (metal names such as Rene 41 with accent)
set "OLDCP="
for /f "tokens=2 delims=:" %%C in ('chcp') do set "OLDCP=%%C"
if defined OLDCP set "OLDCP=%OLDCP: =%"
if defined OLDCP set "OLDCP=%OLDCP:.=%"
chcp 65001 >nul

title Superalloy 3 - Windows build
set "FORMATS=VST3"
if defined AAX_SDK set "FORMATS=VST3 + AAX"
echo.
echo ==========================================================================
echo  SUPERALLOY 3  -  Windows build  -  %FORMATS%  -  %CONFIG% x64
echo  Source  : %SRC%
echo  Build   : %BUILD%
echo  Reports : %REPORTS%
echo  Started : %date% %time%
echo ==========================================================================
if not exist "%REPORTS%" mkdir "%REPORTS%"
if not exist "%REPORTS%" goto :no_reports_dir

rem ============================================================ 1. tools
echo.
echo [1/6] Checking tools
set "S_TOOLS=FAIL"

rem ---- install needs admin: find out now, not after a ten-minute build
if "%DO_INSTALL%"=="0" goto :admin_ok
fltmc >nul 2>&1
if not errorlevel 1 goto :admin_ok
set "FAILMSG=install needs an Administrator command prompt (right-click Command Prompt, Run as administrator). Nothing was built."
goto :failed
:admin_ok

rem ---- Visual Studio 2026 (version 18) with the C++ desktop workload
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" goto :have_vswhere
set "FAILMSG=Visual Studio Installer (vswhere.exe) not found. Install Visual Studio 2026 with Desktop development with C++."
goto :failed
:have_vswhere
"%VSWHERE%" -latest -products * -version "[18.0,19.0)" -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath > "%TMPF%" 2>nul
set "VSPATH="
set /p VSPATH=<"%TMPF%"
if defined VSPATH goto :have_vs
set "FAILMSG=Visual Studio 2026 with the MSVC x64 tools not found. Add Desktop development with C++ in the Visual Studio Installer."
goto :failed
:have_vs
"%VSWHERE%" -latest -products * -version "[18.0,19.0)" -property catalog_productDisplayVersion > "%TMPF%" 2>nul
set "VSVER="
set /p VSVER=<"%TMPF%"
echo   Visual Studio : %VSVER%  (%VSPATH%)

rem ---- CMake that knows the "Visual Studio 18 2026" generator (CMake 4.2+).
rem      Visual Studio's own copy first, then the one on PATH.
set "CMAKE="
call :try_cmake "%VSPATH%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if defined CMAKE goto :have_cmake
set "PATHCMAKE="
for %%X in (cmake.exe) do set "PATHCMAKE=%%~$PATH:X"
if defined PATHCMAKE call :try_cmake "%PATHCMAKE%"
if defined CMAKE goto :have_cmake
set "FAILMSG=No CMake with the Visual Studio 18 2026 generator. Install CMake 4.2 or newer from cmake.org (add to PATH), or update Visual Studio."
goto :failed
:have_cmake
"%CMAKE%" --version > "%TMPF%" 2>&1
set "CMAKEVER="
set /p CMAKEVER=<"%TMPF%"
echo   CMake         : %CMAKEVER%  (%CMAKE%)

rem ---- JUCE 9 (local checkout), or download 9.0.6
set "JUCE_ARG="
if /i "%JUCE_DIR%"=="fetch" goto :juce_fetch
if exist "%JUCE_DIR%\CMakeLists.txt" goto :juce_found
set "FAILMSG=JUCE not found at %JUCE_DIR%. Set JUCE_DIR to your JUCE 9 folder, or run: set JUCE_DIR=fetch"
goto :failed
:juce_found
set "JUCE_VER="
findstr /R /C:"^project *(JUCE VERSION" "%JUCE_DIR%\CMakeLists.txt" > "%TMPF%" 2>nul
for /f "usebackq tokens=3" %%V in ("%TMPF%") do set "JUCE_VER=%%V"
if defined JUCE_VER goto :juce_ver_read
set "FAILMSG=Could not read the JUCE version from %JUCE_DIR%\CMakeLists.txt."
goto :failed
:juce_ver_read
if "%JUCE_VER:~0,2%"=="9." goto :juce_is_9
set "FAILMSG=JUCE at %JUCE_DIR% is version %JUCE_VER%. Superalloy 3 needs JUCE 9 (tested with 9.0.6)."
goto :failed
:juce_is_9
echo   JUCE          : %JUCE_VER%  (%JUCE_DIR%)
if not "%JUCE_VER%"=="9.0.6" echo   NOTE          : Superalloy 3 was verified with JUCE 9.0.6.
set "JUCE_FWD=%JUCE_DIR:\=/%"
set JUCE_ARG="-DWAVRELY_JUCE_DIR=%JUCE_FWD%"
goto :juce_done
:juce_fetch
set "GIT="
for %%X in (git.exe) do set "GIT=%%~$PATH:X"
if defined GIT goto :juce_fetch_ok
set "FAILMSG=JUCE_DIR=fetch downloads JUCE with git, but git is not on PATH."
goto :failed
:juce_fetch_ok
echo   JUCE          : 9.0.6, downloaded from GitHub during configure
:juce_done

rem ---- AAX SDK (optional)
set "AAX_ARG="
if not defined AAX_SDK goto :aax_done
if exist "%AAX_SDK%\Interfaces" goto :aax_ok
set "FAILMSG=AAX_SDK=%AAX_SDK% does not look like the Avid AAX SDK (no Interfaces folder)."
goto :failed
:aax_ok
set "AAX_FWD=%AAX_SDK:\=/%"
set AAX_ARG="-DWAVRELY_AAX_SDK=%AAX_FWD%"
echo   AAX SDK       : %AAX_SDK%
:aax_done

rem ---- pluginval (optional)
set "PV="
if "%DO_PLUGINVAL%"=="0" goto :pv_done
if not defined PLUGINVAL goto :pv_search
if exist "%PLUGINVAL%" set "PV=%PLUGINVAL%"
if defined PV goto :pv_done
set "FAILMSG=PLUGINVAL is set to %PLUGINVAL%, which does not exist."
goto :failed
:pv_search
for %%X in (pluginval.exe) do set "PV=%%~$PATH:X"
if not defined PV if exist "C:\Dev\pluginval\pluginval.exe" set "PV=C:\Dev\pluginval\pluginval.exe"
:pv_done
if defined PV echo   pluginval     : %PV%
if not defined PV if "%DO_PLUGINVAL%"=="1" echo   pluginval     : not found (step 6 will be skipped)
set "S_TOOLS=PASS"

rem ============================================================ 2. configure
echo.
echo [2/6] Configure
set "S_CONF=FAIL"
if "%DO_CLEAN%"=="0" goto :clean_done
if not exist "%BUILD%" goto :clean_done
echo   Deleting build-win (clean) ...
rmdir /s /q "%BUILD%"
if not exist "%BUILD%" goto :clean_done
set "FAILMSG=Could not delete build-win. Close any program using files in it (Visual Studio, a DAW) and try again."
goto :failed
:clean_done
set "HC=ON"
if "%DO_HOSTCHECK%"=="0" set "HC=OFF"
"%CMAKE%" -S "%SRC%" -B "%BUILD%" -G "Visual Studio 18 2026" -A x64 %JUCE_ARG% %AAX_ARG% -DWAVRELY_BUILD_VERIFY=ON -DWAVRELY_BUILD_HOSTCHECK=%HC% -DWAVRELY_BUILD_SNAPSHOT=OFF > "%REPORTS%\configure.log" 2>&1
if errorlevel 1 goto :configure_failed
findstr /C:"compiler identification" /C:"Build files have been written" "%REPORTS%\configure.log"
set "S_CONF=PASS"

rem ============================================================ 3. build
echo.
echo [3/6] Build (all cores; the first build compiles JUCE and takes a few minutes)
set "S_BUILD=FAIL"
if exist "%REPORTS%\build.log" del "%REPORTS%\build.log"
"%CMAKE%" --build "%BUILD%" --config %CONFIG% --parallel -- "/flp:LogFile=%REPORTS%\build.log;Verbosity=normal"
if errorlevel 1 goto :build_failed
if exist "%VST3_OUT%\%VST3_BIN%" goto :vst3_built
set "FAILMSG=The build finished but %VST3_OUT% is missing."
goto :failed
:vst3_built
if not exist "%VERIFY_EXE%" goto :tool_missing
if "%DO_HOSTCHECK%"=="1" if not exist "%HOSTCHECK_EXE%" goto :tool_missing
if not defined AAX_SDK goto :aax_built
if exist "%AAX_OUT%" goto :aax_built
set "FAILMSG=The build finished but %AAX_OUT% is missing."
goto :failed
:aax_built
echo.
findstr /C:"Warning(s)" /C:"Error(s)" "%REPORTS%\build.log"
echo   VST3: %VST3_OUT%
if defined AAX_SDK echo   AAX : %AAX_OUT%  (unsigned: needs PACE wraptool before Pro Tools will load it)
set "S_BUILD=PASS"

rem ============================================================ 4. verify
echo.
echo [4/6] verifySuperalloy3 (engine physics harness, under a minute) ...
set "S_VERIFY=FAIL"
"%VERIFY_EXE%" > "%REPORTS%\verifySuperalloy3_windows.txt" 2>&1
set "RC=%errorlevel%"
type "%REPORTS%\verifySuperalloy3_windows.txt"
if not "%RC%"=="0" goto :verify_failed
findstr /C:"RESULT: ALL TESTS PASSED" "%REPORTS%\verifySuperalloy3_windows.txt" >nul
if errorlevel 1 goto :verify_failed
set "S_VERIFY=PASS"

rem ============================================================ 5. host check
echo.
echo [5/6] hostcheckSuperalloy3 (the built VST3 in a VST3 host) ...
if "%DO_HOSTCHECK%"=="1" goto :run_hostcheck
set "S_HOST=SKIPPED (nohostcheck)"
echo   skipped (nohostcheck)
goto :hostcheck_done
:run_hostcheck
set "S_HOST=FAIL"
rem The EQ is Superalloy 2 at Gate Below: when Superalloy 2 is installed, the host
rem check also proves the EQ path equals it, bit for bit.
set "S2_VST3="
if exist "%CommonProgramFiles%\VST3\Superalloy 2.vst3" set "S2_VST3=%CommonProgramFiles%\VST3\Superalloy 2.vst3"
if defined S2_VST3 echo   EQ reference  : %S2_VST3%
if not defined S2_VST3 echo   EQ reference  : Superalloy 2 not installed (that comparison is skipped)
if defined S2_VST3 goto :hostcheck_with_s2
"%HOSTCHECK_EXE%" "%VST3_OUT%" > "%REPORTS%\hostcheckSuperalloy3_windows.txt" 2>&1
set "RC=%errorlevel%"
goto :hostcheck_ran
:hostcheck_with_s2
"%HOSTCHECK_EXE%" "%VST3_OUT%" "%S2_VST3%" > "%REPORTS%\hostcheckSuperalloy3_windows.txt" 2>&1
set "RC=%errorlevel%"
:hostcheck_ran
type "%REPORTS%\hostcheckSuperalloy3_windows.txt"
if not "%RC%"=="0" goto :hostcheck_failed
findstr /C:"RESULT: ALL CHECKS PASSED" "%REPORTS%\hostcheckSuperalloy3_windows.txt" >nul
if errorlevel 1 goto :hostcheck_failed
set "S_HOST=PASS"
:hostcheck_done

rem ============================================================ 6. pluginval
echo.
echo [6/6] pluginval strictness 10
if defined PV goto :run_pluginval
set "S_PV=SKIPPED (pluginval.exe not found)"
if "%DO_PLUGINVAL%"=="0" set "S_PV=SKIPPED (nopluginval)"
echo   skipped
goto :pluginval_done
:run_pluginval
echo   44.1 / 48 / 88.2 / 96 / 176.4 / 192 / 352.8 kHz x blocks 1 / 64 / 512 / 4096 (several minutes)
set "S_PV=FAIL"
if exist "%REPORTS%\pluginval_windows.txt" del "%REPORTS%\pluginval_windows.txt"
"%PV%" --strictness-level 10 --validate-in-process --sample-rates 44100,48000,88200,96000,176400,192000,352800 --block-sizes 1,64,512,4096 --output-dir "%REPORTS%" --output-filename pluginval_windows.txt --validate "%VST3_OUT%"
if errorlevel 1 goto :pluginval_failed
set "S_PV=PASS"
:pluginval_done

rem ============================================================ install
if "%DO_INSTALL%"=="0" goto :summary
echo.
echo [install] Copying the tested VST3 to %VST3_DEST%
set "S_INSTALL=FAIL"
if not exist "%VST3_DEST%" mkdir "%VST3_DEST%"
robocopy "%VST3_OUT%" "%VST3_DEST%\%VST3_NAME%" /MIR /R:1 /W:1 /NJH /NJS /NP /NFL /NDL > "%TMPF%"
if errorlevel 8 goto :install_failed
fc /b "%VST3_OUT%\%VST3_BIN%" "%VST3_DEST%\%VST3_NAME%\%VST3_BIN%" >nul
if errorlevel 1 goto :install_mismatch
echo   Installed: %VST3_DEST%\%VST3_NAME%
echo   Installed binary is identical to the tested build.
set "S_INSTALL=PASS"
goto :summary

rem ============================================================ failures
:configure_failed
type "%REPORTS%\configure.log"
set "FAILMSG=CMake configure failed (log above, saved as reports\windows\configure.log). If build-win was made by another generator or CMake version, run: build_windows.cmd clean"
goto :failed

:build_failed
set "FAILMSG=Build failed. The errors are above; the full log is reports\windows\build.log."
goto :failed

:tool_missing
set "FAILMSG=The build finished but a test tool is missing from build-win. Run: build_windows.cmd clean"
goto :failed

:verify_failed
set "FAILMSG=verifySuperalloy3 did not pass (report: reports\windows\verifySuperalloy3_windows.txt). Nothing was installed."
goto :failed

:hostcheck_failed
set "FAILMSG=hostcheckSuperalloy3 did not pass (report: reports\windows\hostcheckSuperalloy3_windows.txt). Nothing was installed."
goto :failed

:pluginval_failed
set "FAILMSG=pluginval did not pass (log: reports\windows\pluginval_windows.txt). Nothing was installed."
goto :failed

:install_failed
type "%TMPF%"
set "FAILMSG=Copy failed. Close any DAW or scanner that has Superalloy 3 loaded and run again with: build_windows.cmd install"
goto :failed

:install_mismatch
set "FAILMSG=The installed binary does not match the tested build. Close any DAW and run again with: build_windows.cmd install"
goto :failed

:no_reports_dir
set "FAILMSG=Could not create %REPORTS%."
goto :failed

:failed
set "EXITCODE=1"
echo.
echo   FAILED: %FAILMSG%
goto :summary

rem ============================================================ summary
:summary
call :print_summary
if exist "%REPORTS%" call :print_summary > "%REPORTS%\summary_windows.txt"
goto :finish

:print_summary
echo.
echo ==========================================================================
echo  SUPERALLOY 3  -  Windows build summary
echo  Finished : %date% %time%
echo  Tools ................. %S_TOOLS%
echo  Configure ............. %S_CONF%
echo  Build ................. %S_BUILD%
echo  verifySuperalloy3 ..... %S_VERIFY%
echo  hostcheckSuperalloy3 .. %S_HOST%
echo  pluginval ............. %S_PV%
echo  Install ............... %S_INSTALL%
if "%EXITCODE%"=="0" echo  RESULT: OK
if not "%EXITCODE%"=="0" echo  RESULT: FAILED - %FAILMSG%
if "%S_BUILD%"=="PASS" echo  VST3   : %VST3_OUT%
echo  Reports: %REPORTS%
echo ==========================================================================
exit /b 0

rem ============================================================ helpers
:try_cmake
rem  Sets CMAKE to %1 if that file exists and offers the VS 2026 generator.
if not exist "%~1" exit /b 1
"%~1" --help > "%TMPF%" 2>&1
findstr /C:"Visual Studio 18 2026" "%TMPF%" >nul 2>&1
if errorlevel 1 exit /b 1
set "CMAKE=%~1"
exit /b 0

:badarg
echo Unknown option: %BADARG%
echo.
:usage
echo Usage: build_windows.cmd [clean] [install] [nohostcheck] [nopluginval]
echo.
echo   (no option)   build Release x64 and run verifySuperalloy3, hostcheckSuperalloy3
echo                 and pluginval (if found); reports go to reports\windows
echo   install       then copy the tested VST3 to C:\Program Files\Common Files\VST3
echo                 (run from an Administrator command prompt)
echo   clean         delete build-win first
echo   nohostcheck   skip the host check
echo   nopluginval   skip pluginval
echo.
echo   Settings: JUCE_DIR (default C:\Dev\JUCE, or fetch), AAX_SDK, PLUGINVAL
if defined BADARG exit /b 2
exit /b 0

:finish
if exist "%TMPF%" del "%TMPF%" >nul 2>&1
if defined OLDCP chcp %OLDCP% >nul
if "%INTERACTIVE%"=="1" pause
endlocal & exit /b %EXITCODE%
