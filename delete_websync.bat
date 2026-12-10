@echo off
setlocal EnableExtensions EnableDelayedExpansion

set "COUNT=0"

cd /d "C:\kiwisun\belenus"

if errorlevel 1 (
    echo ERROR: Directory not found.
    pause
    exit /b 1
)

echo Deleting WebSync files...
echo.

for /f "delims=" %%F in ('dir /b /a-d "WebSync*" 2^>nul') do (
    del /f /q "%%F"
    if not exist "%%F" (
        set /a COUNT+=1
        echo Deleted: %%F
    ) else (
        echo ERROR: Unable to delete %%F
    )
)

echo.
echo ----------------------------------------
echo Total deleted files: !COUNT!
echo ----------------------------------------
echo.

endlocal
