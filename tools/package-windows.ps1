# Run in a Windows developer shell with Blood, Clang and the Windows SDK.
$ErrorActionPreference = 'Stop'
Push-Location (Join-Path $PSScriptRoot '..')
try {
    New-Item -ItemType Directory -Force build,dist | Out-Null
    $stage = Join-Path (Get-Location) ("build\.Boltmail." + [guid]::NewGuid().ToString("N"))
    $exe = Join-Path (Get-Location) 'build\Boltmail-package.exe'
    $support = Join-Path (Get-Location) 'build\package-support.exe'
    # Use the compiler paired with the developer shell's STL. The runner's
    # standalone LLVM may be older than the minimum required by these headers.
    $object = Join-Path (Get-Location) 'build\package-support.obj'
    cl.exe /nologo /EHsc /std:c++17 /utf-8 "/Fo$object" "/Fe$support" tools\build-support.cpp
    if ($LASTEXITCODE) { throw 'Could not build the packaging utility' }
    try {
        & $support --stage $stage
        if ($LASTEXITCODE) { throw 'Could not stage Boltmail' }
        Push-Location $stage
        try {
            blood pkg fetch
            if ($LASTEXITCODE) { throw 'Could not fetch and verify locked Blood dependencies' }
            blood build --release --strip-blame --opt 3 -o $exe
            if ($LASTEXITCODE) { throw 'Blood compilation failed' }
        } finally {
            Pop-Location
        }
    } finally {
        if (Test-Path -LiteralPath $stage) { Remove-Item -Recurse -Force -LiteralPath $stage }
    }
    clang -O2 tools\embed-icon.c -o build\embed-icon.exe
    if ($LASTEXITCODE) { throw 'Could not build the icon utility' }
    & .\build\embed-icon.exe build\Boltmail-package.exe assets\boltmail.ico
    if ($LASTEXITCODE) { throw 'Could not embed the Windows app icon' }
    $reply = '{"jsonrpc":"2.0","id":1,"method":"tools/list"}' |
        & .\build\Boltmail-package.exe --mcp --demo | ConvertFrom-Json
    if ($reply.result.tools.name -notcontains 'mail_search') { throw 'MCP smoke test failed' }
    & $support --check-size $exe
    if ($LASTEXITCODE) { throw 'Boltmail package size check failed' }
    Move-Item -Force build\Boltmail-package.exe dist\Boltmail.exe
    Get-Item dist\Boltmail.exe | Select-Object FullName,Length
} finally {
    Pop-Location
}
