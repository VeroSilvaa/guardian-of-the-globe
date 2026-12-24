# Compila o jogo no Windows e monta a pasta "Ben 10" pronta: o programa abre direto no jogo e a ISO fica na pasta "game" ao lado dele.
# As ferramentas vem da pasta "toolpack" da versao oficial do projeto, sem baixar nada. Uso: Compilar.cmd
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$ToolsDir = Join-Path $Root 'tools\portable'
function Parar([string]$motivo) { Write-Host ''; Write-Host $motivo -ForegroundColor Red; exit 1 }

$iso = Get-ChildItem -LiteralPath (Join-Path $Root 'game') -Filter *.iso -ErrorAction SilentlyContinue | Sort-Object Name | Select-Object -First 1
if (-not $iso) {
    New-Item -ItemType Directory -Force -Path (Join-Path $Root 'game') | Out-Null
    Parar "Coloque a ISO do jogo em $Root\game e rode de novo."
}

# 1. ferramentas
$bash = Join-Path $ToolsDir 'mingit\usr\bin\bash.exe'
$falta = @('third_party\wgpu-native\lib\libwgpu_native.a', 'third_party\sdl2\lib\libSDL2.dll.a') | Where-Object { -not (Test-Path -LiteralPath (Join-Path $Root $_)) }
if ($falta -or -not (Test-Path -LiteralPath $bash)) {
    $pasta = Join-Path $Root 'toolpack'
    $zip = @((Join-Path $Root 'toolpack.zip'), (Join-Path $pasta 'toolpack.zip')) | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
    if (-not $zip -and (Test-Path -LiteralPath (Join-Path $pasta 'toolpack.zip.part1'))) {
        Write-Host 'Juntando as partes do toolpack...'
        $zip = Join-Path $pasta 'toolpack.zip'
        $saida = [IO.File]::Create("$zip.tmp")
        try {
            for ($i = 1; Test-Path -LiteralPath "$zip.part$i"; $i++) {
                $bytes = [IO.File]::ReadAllBytes("$zip.part$i"); $saida.Write($bytes, 0, $bytes.Length)
            }
        } finally { $saida.Close() }
        $soma = Join-Path $pasta 'toolpack.sha256'
        if ((Test-Path -LiteralPath $soma) -and (Get-FileHash -LiteralPath "$zip.tmp" -Algorithm SHA256).Hash -ne ([string](Get-Content -LiteralPath $soma -TotalCount 1)).Trim()) {
            Remove-Item -LiteralPath "$zip.tmp" -Force
            Parar 'O toolpack esta incompleto ou alterado: copie a pasta de novo.'
        }
        Move-Item -LiteralPath "$zip.tmp" -Destination $zip -Force
    }
    if (-not $zip) { Parar "Falta a pasta toolpack em $Root. Ela vem na versao oficial do projeto (docs\FORK-WINDOWS.md)." }
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $Root 'scripts\toolpack.ps1') -Extract $zip -ForApp
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $bash)) { Parar 'As ferramentas nao foram instaladas.' }
}

# 2. traducao e compilacao
$projeto = $Root
. (Join-Path $ToolsDir 'env.ps1') -Quiet -Keep 'PS2_JOBS'
$Root = $projeto   # o env.ps1 define $root (o PowerShell nao diferencia maiusculas) e trocava a pasta do projeto
Set-Location -LiteralPath $Root
# com as gravacoes de games\ben10 (pacote privado) nao precisa explorar o jogo de novo
$opcoes = @('--native-only')
if (@(Get-ChildItem -LiteralPath (Join-Path $Root 'games\ben10\vu1') -ErrorAction SilentlyContinue).Count -gt 0) { $opcoes += '--no-explore' }
& $bash 'scripts/port.sh' 'ben10' ($iso.FullName -replace '\\', '/') @opcoes
if ($LASTEXITCODE -ne 0) { Parar 'A compilacao parou: veja as ultimas linhas acima.' }

# 3. a pasta pronta
$pronto = Join-Path $Root 'dist\Ben 10'
New-Item -ItemType Directory -Force -Path (Join-Path $pronto 'game') | Out-Null
$feito = Join-Path $Root 'build\native-ben10'
Copy-Item -LiteralPath (Join-Path $feito 'ps2run.exe') -Destination (Join-Path $pronto 'Ben 10.exe') -Force
Get-ChildItem -LiteralPath $feito -Filter *.dll | Copy-Item -Destination $pronto -Force
Write-Host ''
Write-Host "Pronto: $pronto" -ForegroundColor Green
Write-Host 'Coloque a ISO na pasta game de la e abra "Ben 10.exe".'
Write-Host 'Essa pasta tem codigo do jogo: e para uso proprio, nao publique.'
