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
# LAN para 2: os dois PCs abrem por este atalho (com o terceiro jogador desligado nos dois)
$lan = @('@echo off', 'rem Ben 10 em LAN, 2 jogadores. No menu do jogo: LAN. Um cria a sala, o outro entra nela.', 'cd /d "%~dp0"', 'set PS2_COOP3=0', 'start "" "%~dp0Ben 10.exe"')
[IO.File]::WriteAllLines((Join-Path $pronto 'Ben 10 - LAN.cmd'), $lan, (New-Object Text.UTF8Encoding $false))
# atualizar.ini: o programa pergunta ao GitHub se o fork tem versao nova (host/update_win.cpp); repositorio, branch e pular continuam como estavam
$ini = Join-Path $pronto 'atualizar.ini'
$cfg = [ordered]@{ repositorio = 'VeroSilvaa/guardian-of-the-globe'; branch = 'windows-3-jogadores'; versao = ''; projeto = $Root; pular = '' }
if (Test-Path -LiteralPath $ini) { foreach ($l in Get-Content -LiteralPath $ini) { if ($l -match '^\s*([^#=]+?)\s*=\s*(.*?)\s*$' -and $cfg.Contains($matches[1])) { $cfg[$matches[1]] = $matches[2] } } }
$cfg.projeto = $Root
$git = Join-Path $ToolsDir 'mingit\cmd\git.exe'
$cfg.versao = if ((Test-Path -LiteralPath (Join-Path $Root '.git')) -and (Test-Path -LiteralPath $git)) { (& $git -C $Root rev-parse HEAD).Trim() }
              elseif (Test-Path -LiteralPath (Join-Path $Root 'versao.txt')) { (Get-Content -LiteralPath (Join-Path $Root 'versao.txt') -TotalCount 1).Trim() } else { '' }
$linhas = @('# Ben 10.exe pergunta ao GitHub se ha versao nova deste fork ao abrir (PS2_UPDATE=0 desliga). Escrito por scripts\windows\compilar.ps1.')
foreach ($k in $cfg.Keys) { $linhas += "$k = $($cfg[$k])" }
[IO.File]::WriteAllLines($ini, $linhas, (New-Object Text.UTF8Encoding $false))
Write-Host ''
Write-Host "Pronto: $pronto" -ForegroundColor Green
Write-Host 'Coloque a ISO na pasta game de la e abra "Ben 10.exe".'
Write-Host 'Essa pasta tem codigo do jogo: e para uso proprio, nao publique.'
