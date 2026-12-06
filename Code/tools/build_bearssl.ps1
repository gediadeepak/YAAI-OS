param([Parameter(Mandatory)][string]$LlvmBin)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$build = Join-Path $root 'build\bearssl'
$archive = Join-Path $root 'third_party\bearssl-0.6.tar.gz'
$source = Join-Path $build 'bearssl-0.6'
$objects = Join-Path $build 'obj'
$library = Join-Path $build 'bearssl.lib'
$shim = Join-Path $root 'third_party\freestanding\string.h'
$stamp = Join-Path $build 'inputs.txt'

$archiveHash = (Get-FileHash -LiteralPath $archive).Hash
if ($archiveHash -ne '6705BBA1714961B41A728DFC5DEBBE348D2966C117649392F8C8139EFC83FF14') {
    throw 'BearSSL archive checksum does not match the pinned release.'
}
$inputs = @($archiveHash, (Get-FileHash -LiteralPath $shim).Hash,
    (Get-FileHash -LiteralPath $PSCommandPath).Hash, (Get-Item "$LlvmBin\clang.exe").VersionInfo.FileVersion) -join ':'
if ((Test-Path -LiteralPath $stamp) -and (Test-Path -LiteralPath $library) -and
    (Test-Path -LiteralPath "$source\inc\bearssl.h") -and (Get-Content -LiteralPath $stamp -Raw).Trim() -eq $inputs) {
    return
}
New-Item -ItemType Directory -Force $objects | Out-Null
& tar.exe -xzf $archive -C $build
if ($LASTEXITCODE -ne 0) { throw 'Extracting BearSSL failed.' }
$flags = @('--target=x86_64-pc-windows-msvc','-O2','-std=c11','-ffreestanding','-fno-builtin',
    '-fno-stack-protector','-mno-stack-arg-probe','-mno-red-zone','-DBR_AES_X86NI=0','-DBR_RDRAND=0',
    '-DBR_SSE2=0','-DBR_USE_UNIX_TIME=0','-DBR_USE_WIN32_TIME=0','-DBR_USE_URANDOM=0','-DBR_USE_WIN32_RAND=0')
Push-Location $objects
try {
    $sources = Get-ChildItem -LiteralPath "$source\src" -Recurse -Filter '*.c' | Sort-Object FullName
    # These modules probe CPU intrinsics even when their implementations are disabled.
    foreach ($file in $sources) {
        $contents = [IO.File]::ReadAllText($file.FullName)
        if ($contents.Contains('#define BR_ENABLE_INTRINSICS')) {
            $contents = $contents -replace '(?m)^#define BR_ENABLE_INTRINSICS[^\r\n]*',''
            [IO.File]::WriteAllText($file.FullName,$contents)
        }
    }
    $compilerArgs = $flags + @('-I../../../third_party/freestanding','-I../bearssl-0.6/inc','-I../bearssl-0.6/src','-c')
    $compilerArgs += $sources | ForEach-Object { '../bearssl-0.6/' + $_.FullName.Substring($source.Length + 1).Replace('\','/') }
    $compilerArgs | Set-Content -Encoding Ascii -LiteralPath 'compile.rsp'
    & "$LlvmBin\clang.exe" '@compile.rsp'
    if ($LASTEXITCODE -ne 0) { throw 'Compiling BearSSL failed.' }
    $objectFiles = $sources | ForEach-Object { $_.BaseName + '.o' }
    $objectFiles | Set-Content -Encoding Ascii -LiteralPath 'objects.rsp'
    & "$LlvmBin\llvm-lib.exe" "/out:$library" '@objects.rsp'
    if ($LASTEXITCODE -ne 0) { throw 'Archiving BearSSL failed.' }
    Set-Content -Encoding Ascii -LiteralPath $stamp -Value $inputs
} finally {
    Pop-Location
}
