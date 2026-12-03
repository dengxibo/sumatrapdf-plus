# Fix phantom IntelliSense errors in Windows SDK gdiplusfont.h (E0020/E0276).
# These are not compiler errors; bun ./cmd/build.ts reports 0 errors.
# Close Visual Studio before running this script.

$ErrorActionPreference = 'Stop'

$vsSettingsRoot = Join-Path $env:LOCALAPPDATA 'Microsoft\VisualStudio'
$settingsFiles = Get-ChildItem -Path $vsSettingsRoot -Recurse -Filter 'CurrentSettings.vssettings' -ErrorAction SilentlyContinue

if (-not $settingsFiles) {
    Write-Error "No CurrentSettings.vssettings found under $vsSettingsRoot"
}

if (Get-Process devenv -ErrorAction SilentlyContinue) {
    Write-Error 'Visual Studio is running. Close all VS instances, then run this script again.'
}

$replacements = @{
    '<PropertyValue name="DisableDatabaseImplicitFiles">false</PropertyValue>' = '<PropertyValue name="DisableDatabaseImplicitFiles">true</PropertyValue>'
    '<PropertyValue name="DisableIntelliSenseErrorsInErrorList">false</PropertyValue>' = '<PropertyValue name="DisableIntelliSenseErrorsInErrorList">true</PropertyValue>'
    '<PropertyValue name="Enable64bitIntelliSense">false</PropertyValue>' = '<PropertyValue name="Enable64bitIntelliSense">true</PropertyValue>'
}

foreach ($file in $settingsFiles) {
    $content = Get-Content -LiteralPath $file.FullName -Raw
    $updated = $content
    foreach ($pair in $replacements.GetEnumerator()) {
        $updated = $updated.Replace($pair.Key, $pair.Value)
    }
    if ($updated -ne $content) {
        Set-Content -LiteralPath $file.FullName -Value $updated -NoNewline -Encoding UTF8
        Write-Host "Updated $($file.FullName)"
    } else {
        Write-Host "No changes needed in $($file.FullName)"
    }
}

$vsFolder = Join-Path $PSScriptRoot '.vs'
if (Test-Path -LiteralPath $vsFolder) {
    Remove-Item -LiteralPath $vsFolder -Recurse -Force
    Write-Host "Removed $vsFolder"
}

Write-Host ''
Write-Host 'Done. Reopen vs2022\SumatraPDF.sln, then use Error List filter: Build Only.'
