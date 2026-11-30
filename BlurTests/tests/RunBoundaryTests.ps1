param(
  [Parameter(Mandatory = $true)][string]$GlmInclude,
  [string]$Clang = 'clang++',
  [switch]$AddressSanitizer
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$build = Join-Path $repo 'build/blur-boundary'
New-Item -ItemType Directory -Force $build | Out-Null

# Check the real OpenCL source, then run its indexing logic on the host.
# This deliberately avoids submitting kernels to a potentially unstable GPU.
$source = [IO.File]::ReadAllText((Join-Path $repo 'BlurTests/GaussBlurEngine.cpp'))
$matches = [regex]::Matches($source, 'R"V0G0N\(([\s\S]*?)\)V0G0N"')
if($matches.Count -ne 2) { throw 'Expected two blur kernel source strings' }
$kernels = ($matches | ForEach-Object { $_.Groups[1].Value }) -join "`n"
$kernelPath = Join-Path $build 'kernels.cl'
[IO.File]::WriteAllText($kernelPath, $kernels)
& $Clang -x cl '-cl-std=CL2.0' -fsyntax-only $kernelPath
if($LASTEXITCODE -ne 0) { throw 'OpenCL syntax check failed' }

$hostKernels = $kernels.Replace('global ', '').Replace('void kernel ', 'void ').Replace('(float3)(', 'float3(')
[IO.File]::WriteAllText((Join-Path $build 'kernels-host.h'), $hostKernels)
$executable = Join-Path $build 'BoundaryTests.exe'
$compileArgs = @(
  '-std=c++23', '-O1', "-I$repo", "-I$GlmInclude", "-I$build",
  (Join-Path $PSScriptRoot 'BoundaryTests.cpp'),
  (Join-Path $repo 'BlurTests/BoxBlur.cpp'), '-o', $executable
)
if($AddressSanitizer) { $compileArgs += '-fsanitize=address' }
& $Clang @compileArgs
if($LASTEXITCODE -ne 0) { throw 'Boundary test build failed' }

$originalPath = $env:PATH
try {
  if($AddressSanitizer) {
    $runtimeDll = & $Clang '-print-file-name=clang_rt.asan_dynamic-x86_64.dll'
    if($LASTEXITCODE -ne 0 -or !(Test-Path -LiteralPath $runtimeDll)) {
      throw 'Cannot locate AddressSanitizer runtime'
    }
    $runtimeDirectory = Split-Path -Parent $runtimeDll
    $env:PATH = "$runtimeDirectory;$originalPath"
  }
  & $executable
  if($LASTEXITCODE -ne 0) { throw "Boundary tests failed: $LASTEXITCODE" }
}
finally {
  $env:PATH = $originalPath
}
