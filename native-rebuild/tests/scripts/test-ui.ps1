# Runs the page tests (ui/tests/*.test.js) with jsdom, so the DOM regressions
# run instead of skipping. jsdom lives outside the repository in
# build-artifacts/ui-test-deps; install it once with -Install (needs network).
param([switch]$Install, [string]$Filter = '*.test.js')
$ErrorActionPreference = 'Stop'
$workspace = Split-Path (Split-Path (Split-Path $PSScriptRoot -Parent) -Parent) -Parent
$deps = Join-Path $workspace 'build-artifacts\ui-test-deps'
$api = Join-Path $deps 'node_modules\jsdom\lib\api.js'
if (-not (Test-Path $api)) {
    if (-not $Install) {
        Write-Error "jsdom not found at $api. Run with -Install (npm install jsdom@26.1.0 into build-artifacts\ui-test-deps)."
    }
    New-Item -ItemType Directory -Force $deps | Out-Null
    npm install --prefix $deps --no-save --no-audit --no-fund jsdom@26.1.0
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
$env:LUME_JSDOM_PATH = $api
# ui-staging.test.js runs StageUi.cmake through $env:CMAKE or cmake on PATH. Outside an
# MSVC prompt cmake is usually not on PATH, so reuse the one a configured build recorded.
if (-not $env:CMAKE -and -not (Get-Command cmake -ErrorAction SilentlyContinue)) {
    foreach ($config in 'release', 'debug') {
        $cache = Join-Path $workspace "build-artifacts\native-rebuild\$config\CMakeCache.txt"
        if (-not (Test-Path $cache)) { continue }
        $line = Select-String -Path $cache -Pattern '^CMAKE_COMMAND:INTERNAL=(.+)$' | Select-Object -First 1
        if ($line -and (Test-Path $line.Matches[0].Groups[1].Value)) { $env:CMAKE = $line.Matches[0].Groups[1].Value; break }
    }
}
Push-Location (Join-Path $workspace 'native-rebuild\ui')
try {
    node --test (Get-ChildItem tests -Filter $Filter | ForEach-Object { "tests/$($_.Name)" })
    exit $LASTEXITCODE
} finally { Pop-Location }
