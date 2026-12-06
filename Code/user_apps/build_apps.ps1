param([string]$LlvmBin='C:\Program Files\LLVM\bin')
$ErrorActionPreference='Stop'
$source=$PSScriptRoot
$output=Join-Path (Split-Path $source -Parent) 'build/apps'
New-Item -ItemType Directory -Force $output | Out-Null
foreach($name in @('hello','crash','notes')) {
 & "$LlvmBin/clang.exe" --target=x86_64-unknown-none-elf -c "$source/$name.S" -o "$output/$name.o"
 if($LASTEXITCODE -ne 0){throw "App assembly failed: $name"}
 & "$LlvmBin/ld.lld.exe" -nostdlib -static -z max-page-size=4096 -T "$source/app.ld" "$output/$name.o" -o "$output/$name.elf"
 if($LASTEXITCODE -ne 0){throw "App linking failed: $name"}
}
Write-Output "Built separate ELF64 apps: $output"
