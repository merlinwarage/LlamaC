# Makes the release zip from the built programs: release\<version>\llamac-v<version>_w32_64.zip (or in -OutDir).
# Run build.bat and kanban\build.bat first. The version is LLAMAC_VERSION in llamac.c; both programs must carry it.
# The default settings in the zip are tools\settings.v2.txt, never the ones in dist\data (they may be in use).
param([string]$OutDir)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$m = [regex]::Match([IO.File]::ReadAllText("$root\llamac.c"), '(?m)^#define LLAMAC_VERSION L"(\d+\.\d+\.\d+)"')
if (!$m.Success) { throw 'LLAMAC_VERSION not found in llamac.c' }
$ver = $m.Groups[1].Value
foreach ($e in 'llamac.exe', 'kanban.exe') {
    $v = (Get-Item "$root\dist\$e").VersionInfo.ProductVersion
    if ($v -ne $ver) { throw "dist\$e has version '$v', llamac.c has ${ver}: build it again" }
}
if (!$OutDir) { $OutDir = "$root\release\$ver" }
$OutDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir)
$zip = "$OutDir\llamac-v${ver}_w32_64.zip"
if (Test-Path $zip) { throw "$zip exists already" }
$st = Join-Path ([IO.Path]::GetTempPath()) ('llamac-pkg-' + [guid]::NewGuid().ToString('N'))
try {
    foreach ($d in 'data\knowledge', 'data\kb', 'data\kv', 'docs', 'project-root') { [void](New-Item -ItemType Directory "$st\$d") }
    Copy-Item "$root\dist\llamac.exe", "$root\dist\kanban.exe", "$root\README.md", "$root\PRIVACY.md" $st
    Copy-Item "$root\kanban\README.md" "$st\KANBAN.md"
    Copy-Item "$root\docs\*.png", "$root\docs\reference.md" "$st\docs"
    # mcp.json from the example: the one in dist\data may hold the user's own servers and keys
    Copy-Item "$root\dist\data\mcp.json.example" "$st\data\mcp.json"
    Copy-Item "$root\dist\data\mcp.json.example", "$root\tools\settings.v2.txt" "$st\data"
    $pj = "$st\data\prompts.json" # as committed, for the same reason
    & cmd /d /c "git -C `"$root`" show HEAD:dist/data/prompts.json > `"$pj`""
    if ($LASTEXITCODE) { throw 'git show prompts.json failed' }
    [void](New-Item -ItemType Directory -Force $OutDir)
    & "$env:SystemRoot\System32\tar.exe" -a -cf $zip -C $st llamac.exe kanban.exe README.md KANBAN.md PRIVACY.md data docs project-root
    if ($LASTEXITCODE) { throw 'tar failed' }
}
finally { if (Test-Path $st) { Remove-Item -Recurse -Force $st } }
"$zip"
"SHA-256 $((Get-FileHash $zip -Algorithm SHA256).Hash.ToLower())"
